/*
    HarmWarp.cpp
    A harmonic frequency warping UGen for SuperCollider
    
    Warps frequency space so that harmonics become "attractive" -
    frequencies near harmonic ratios are pulled toward them, creating
    extended "zones" around each harmonic.
    
    The warping operates in log2 space (pitch space), where:
    - Octaves are evenly spaced (distance of 1.0)
    - Harmonics 1,2,3,4... map to 0, 1, log2(3), 2, log2(5)...
    
    Algorithm:
    For each input frequency, find the two nearest harmonic grid points
    and apply a smooth "pull" toward the closer one based on a 
    controllable attraction curve.
*/

#include "SC_PlugIn.h"
#include <cmath>
#include <algorithm>
#include <vector>

static InterfaceTable *ft;

// Maximum harmonics to consider
constexpr int MAX_HARMONICS = 32;
constexpr int MAX_GRID_SIZE = 512;

//------------------------------------------------------------
// HarmWarp Unit struct
//------------------------------------------------------------
struct HarmWarp : public Unit
{
    // Cached harmonic grid in log2 space
    float grid[MAX_GRID_SIZE];
    int gridSize;
    
    // Cached parameters for detecting changes
    float cachedFundamental;
    float cachedN;
    float cachedMinFreq;
    float cachedMaxFreq;
    
    // Last computed output (for sample-and-hold mode)
    float lastOutput;
};

//------------------------------------------------------------
// Utility functions
//------------------------------------------------------------

// Fast log2 approximation (can use std::log2 for accuracy)
inline float fastLog2(float x) {
    return std::log2(x);
}

// Fast pow2 approximation
inline float fastPow2(float x) {
    return std::exp2(x);
}

// Attempt to use different attraction curve shapes
enum CurveType {
    CURVE_PLATEAU = 0,    // Flat zone with smooth edges (original behavior)
    CURVE_GAUSSIAN,       // Gaussian-like attraction
    CURVE_COSINE,         // Cosine-based smooth curve
    CURVE_QUARTIC         // Quartic (x^4) for sharper edges
};

// Compute attraction factor: how much to pull toward nearest harmonic
// Returns value in [0, 1] where 1 = full pull (output = harmonic)
// d = normalized distance (0 = at harmonic, 1 = at midpoint between harmonics)
// shape controls the curve type
inline float attractionCurve(float d, float strength, int curveType) {
    // d should be in [0, 1], clamped for safety
    d = std::max(0.0f, std::min(1.0f, d));
    
    // strength controls how wide the attraction zone is
    // higher strength = wider pull
    float scaledD = d / std::max(0.01f, strength);
    
    if (scaledD >= 1.0f) return 0.0f; // Outside attraction zone
    
    float t;
    switch (curveType) {
        case CURVE_GAUSSIAN:
            // Gaussian-like: exp(-k*d^2)
            t = scaledD * scaledD * 4.0f; // scale for reasonable falloff
            return std::exp(-t);
            
        case CURVE_COSINE:
            // Raised cosine: smooth and natural
            return 0.5f * (1.0f + std::cos(scaledD * M_PI));
            
        case CURVE_QUARTIC:
            // Quartic: (1-d^2)^2, sharper plateau edges
            t = 1.0f - scaledD * scaledD;
            return t * t;
            
        case CURVE_PLATEAU:
        default:
            // Hermite-like plateau: flat in center, smooth edges
            // Based on smoothstep derivative
            if (scaledD < 0.3f) return 1.0f; // Flat center
            float edge = (scaledD - 0.3f) / 0.7f; // 0 to 1 in edge region
            return 1.0f - edge * edge * (3.0f - 2.0f * edge); // smoothstep
    }
}

// Build the harmonic grid: all octave transpositions of ODD harmonics 1..N
// within the frequency range, stored as log2(freq/fundamental)
// 
// Only odd harmonics introduce new pitch classes:
//   1 = unison, 3 = fifth, 5 = major third, 7 = minor seventh, etc.
// Even harmonics (2,4,6,8...) are octave-equivalent to lower odd harmonics.
//
// The 'n' parameter now means "include odd harmonics up to n"
// e.g., n=7 includes harmonics 1, 3, 5, 7
static void buildHarmonicGrid(
    float* grid, 
    int& gridSize,
    int maxHarmonic,
    float fundamental,
    float minFreq,
    float maxFreq
) {
    std::vector<float> ratios;
    ratios.reserve(MAX_GRID_SIZE);
    
    float minLog2 = fastLog2(minFreq / fundamental);
    float maxLog2 = fastLog2(maxFreq / fundamental);
    
    // For each ODD harmonic n = 1, 3, 5, 7, ..., up to maxHarmonic
    for (int n = 1; n <= maxHarmonic; n += 2) {
        float baseLog2 = fastLog2((float)n);
        
        // Generate octaves downward
        for (int k = 0; k < 20; k++) {
            float log2Ratio = baseLog2 - (float)k;
            if (log2Ratio < minLog2) break;
            if (log2Ratio <= maxLog2) {
                ratios.push_back(log2Ratio);
            }
        }
        
        // Generate octaves upward
        for (int k = 1; k < 20; k++) {
            float log2Ratio = baseLog2 + (float)k;
            if (log2Ratio > maxLog2) break;
            if (log2Ratio >= minLog2) {
                ratios.push_back(log2Ratio);
            }
        }
    }
    
    // Sort and remove duplicates
    std::sort(ratios.begin(), ratios.end());
    auto last = std::unique(ratios.begin(), ratios.end(), 
        [](float a, float b) { return std::abs(a - b) < 1e-6f; });
    ratios.erase(last, ratios.end());
    
    // Copy to output array
    gridSize = std::min((int)ratios.size(), MAX_GRID_SIZE);
    for (int i = 0; i < gridSize; i++) {
        grid[i] = ratios[i];
    }
}

// Find the two grid points bracketing the input value
// Returns indices i0, i1 such that grid[i0] <= x <= grid[i1]
// Returns false if x is outside the grid
static bool findBracket(
    const float* grid, 
    int gridSize,
    float x,
    int& i0,
    int& i1
) {
    if (gridSize == 0) return false;
    if (x < grid[0] || x > grid[gridSize - 1]) return false;
    
    // Binary search for the bracket
    int lo = 0, hi = gridSize - 1;
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (grid[mid] <= x) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    
    i0 = lo;
    i1 = hi;
    return true;
}

// Main warping function
static float warpFrequency(
    float freqIn,
    float fundamental,
    const float* grid,
    int gridSize,
    float strength,   // attraction strength (0 = none, 1 = full plateau)
    int curveType
) {
    if (freqIn <= 0.0f || fundamental <= 0.0f || gridSize == 0) {
        return freqIn;
    }
    
    // Convert to log2 space relative to fundamental
    float xIn = fastLog2(freqIn / fundamental);
    
    // Find bracketing grid points
    int i0, i1;
    if (!findBracket(grid, gridSize, xIn, i0, i1)) {
        // Outside grid range - return identity
        return freqIn;
    }
    
    float g0 = grid[i0];
    float g1 = grid[i1];
    
    // Handle case where we're exactly on a grid point
    if (std::abs(g1 - g0) < 1e-9f) {
        return fundamental * fastPow2(g0);
    }
    
    // Compute position between grid points [0, 1]
    float alpha = (xIn - g0) / (g1 - g0);
    
    // Determine which harmonic is closer and compute normalized distance
    float targetLog2;
    float normalizedDist;
    
    if (alpha <= 0.5f) {
        // Closer to g0
        targetLog2 = g0;
        normalizedDist = alpha * 2.0f; // 0 at g0, 1 at midpoint
    } else {
        // Closer to g1
        targetLog2 = g1;
        normalizedDist = (1.0f - alpha) * 2.0f; // 0 at g1, 1 at midpoint
    }
    
    // Compute attraction factor
    float attraction = attractionCurve(normalizedDist, strength, curveType);
    
    // Blend between input and target
    float xOut = xIn + attraction * (targetLog2 - xIn);
    
    // Convert back to linear frequency
    return fundamental * fastPow2(xOut);
}

//------------------------------------------------------------
// DSP Functions
//------------------------------------------------------------

// Control-rate calculation
// Updates every control period when trig > 0 (default behavior)
// When trig <= 0, holds last value (sample-and-hold mode)
static void HarmWarp_next_k(HarmWarp *unit, int inNumSamples)
{
    float freqIn     = IN0(0);
    float fundamental = IN0(1);
    float n          = IN0(2);
    float strength   = IN0(3);
    int curveType    = (int)IN0(4);
    float minFreq    = IN0(5);
    float maxFreq    = IN0(6);
    float trig       = IN0(7);
    float *out       = OUT(0);
    
    // Check if we need to rebuild the grid
    if (std::abs(fundamental - unit->cachedFundamental) > 0.001f ||
        std::abs(n - unit->cachedN) > 0.001f ||
        std::abs(minFreq - unit->cachedMinFreq) > 1.0f ||
        std::abs(maxFreq - unit->cachedMaxFreq) > 1.0f)
    {
        unit->cachedFundamental = fundamental;
        unit->cachedN = n;
        unit->cachedMinFreq = minFreq;
        unit->cachedMaxFreq = maxFreq;
        
        int maxHarmonic = std::max(1, std::min(MAX_HARMONICS, (int)std::round(n)));
        float minF = std::max(10.0f, std::min(1000.0f, minFreq));
        float maxF = std::min(22050.0f, std::max(minF, maxFreq));
        buildHarmonicGrid(unit->grid, unit->gridSize, maxHarmonic, fundamental, minF, maxF);
    }
    
    // Update behavior:
    // - trig > 0: update every control period (normal continuous operation)
    // - trig <= 0: hold last value (sample-and-hold mode)
    bool shouldUpdate = (trig > 0.0f);
    
    if (shouldUpdate) {
        float str = std::max(0.0f, std::min(1.0f, strength));
        int ct = std::max(0, std::min(3, curveType));
        
        unit->lastOutput = warpFrequency(
            freqIn, fundamental, 
            unit->grid, unit->gridSize,
            str, ct
        );
    }
    
    out[0] = unit->lastOutput;
}

// Audio-rate calculation (continuous processing)
static void HarmWarp_next_a(HarmWarp *unit, int inNumSamples)
{
    float *freqIn    = IN(0);
    float fundamental = IN0(1);
    float n          = IN0(2);
    float strength   = IN0(3);
    int curveType    = (int)IN0(4);
    float minFreq    = IN0(5);
    float maxFreq    = IN0(6);
    // Input 7 (trig) ignored in audio mode
    float *out       = OUT(0);
    
    // Check if we need to rebuild the grid
    if (std::abs(fundamental - unit->cachedFundamental) > 0.001f ||
        std::abs(n - unit->cachedN) > 0.001f ||
        std::abs(minFreq - unit->cachedMinFreq) > 1.0f ||
        std::abs(maxFreq - unit->cachedMaxFreq) > 1.0f)
    {
        unit->cachedFundamental = fundamental;
        unit->cachedN = n;
        unit->cachedMinFreq = minFreq;
        unit->cachedMaxFreq = maxFreq;
        
        int maxHarmonic = std::max(1, std::min(MAX_HARMONICS, (int)std::round(n)));
        float minF = std::max(10.0f, std::min(1000.0f, minFreq));
        float maxF = std::min(22050.0f, std::max(minF, maxFreq));
        buildHarmonicGrid(unit->grid, unit->gridSize, maxHarmonic, fundamental, minF, maxF);
    }
    
    float str = std::max(0.0f, std::min(1.0f, strength));
    int ct = std::max(0, std::min(3, curveType));
    
    for (int i = 0; i < inNumSamples; i++) {
        out[i] = warpFrequency(
            freqIn[i], fundamental,
            unit->grid, unit->gridSize,
            str, ct
        );
    }
}

//------------------------------------------------------------
// Constructor
//------------------------------------------------------------
static void HarmWarp_Ctor(HarmWarp *unit)
{
    // Initialize cache
    unit->cachedFundamental = -1.0f;
    unit->cachedN = -1.0f;
    unit->cachedMinFreq = -1.0f;
    unit->cachedMaxFreq = -1.0f;
    unit->gridSize = 0;
    unit->lastOutput = 0.0f;
    
    // Get initial parameters
    float fundamental = IN0(1);
    float n = IN0(2);
    float minFreq = IN0(5);
    float maxFreq = IN0(6);
    
    // Build initial grid
    unit->cachedFundamental = fundamental;
    unit->cachedN = n;
    unit->cachedMinFreq = minFreq;
    unit->cachedMaxFreq = maxFreq;
    
    int maxHarmonic = std::max(1, std::min(MAX_HARMONICS, (int)std::round(n)));
    float minF = std::max(10.0f, std::min(1000.0f, minFreq));
    float maxF = std::min(22050.0f, std::max(minF, maxFreq));
    buildHarmonicGrid(unit->grid, unit->gridSize, maxHarmonic, fundamental, minF, maxF);
    
    // Choose calculation function based on input rate
    if (INRATE(0) == calc_FullRate) {
        SETCALC(HarmWarp_next_a);
    } else {
        SETCALC(HarmWarp_next_k);
    }
    
    // Calculate first sample
    float freqIn = IN0(0);
    float strength = std::max(0.0f, std::min(1.0f, IN0(3)));
    int curveType = std::max(0, std::min(3, (int)IN0(4)));
    
    unit->lastOutput = warpFrequency(
        freqIn, fundamental,
        unit->grid, unit->gridSize,
        strength, curveType
    );
    
    OUT0(0) = unit->lastOutput;
}

//------------------------------------------------------------
// Plugin Entry Point
//------------------------------------------------------------
PluginLoad(HarmWarp)
{
    ft = inTable;
    DefineSimpleUnit(HarmWarp);
}
