/*
    Coupling - Adaptive attraction/repulsion for multi-agent coordination
    
    A stateful UGen that computes forces between a value and multiple targets,
    enabling niche-finding, harmonic attraction, and adaptive coupling.
    
    positive weights = attraction (exponential approach)
    negative weights = repulsion (inverse distance, niche finding)
    
    Domain (coordinate system for distances):
    0 = log2 (good for pitch Hz, tempo, rhythm ratios)
    1 = linear (good for pan, mix, generic 0-1 params)
    
    Mode (what to attract/repel to):
    0 = harmonic (snap to nearest octave/fifth, including unison)
    1 = absolute (snap to exact value)
    
    The UGen maintains internal state (current value and velocity) for
    smooth, inertial motion.
*/

#include "SC_PlugIn.h"
#include <cmath>
#include <algorithm>

static InterfaceTable *ft;

static const int MAX_TARGETS = 16;
static const double LOG2_FIFTH = 0.5849625007211562;   // log2(3/2)
static const double SCALE_FACTOR = 0.1;                // 10% of range
static const double SCALE_MIN = 0.001;
static const double EPSILON = 1e-10;
static const double MAX_FORCE = 10.0;                  // cap repulsion force

struct Coupling : public Unit {
    double m_workVal;     // current value in working space (log2 or linear)
    double m_velocity;    // velocity in working space
    double m_lastFinite;  // last known finite output value (for recovery)
    int m_numTargets;
    int m_domain;         // track domain to detect changes
};

extern "C" {
    void Coupling_Ctor(Coupling *unit);
    void Coupling_next_k(Coupling *unit, int nSamples);
}

// ============================================================
// Helper functions
// ============================================================

// Safe clamp that handles NaN/Inf
static inline double cp_clamp_safe(double x, double lo, double hi, double fallback) {
    if (!std::isfinite(x)) return fallback;
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline double cp_sanitize(double x, double fallback = 0.0) {
    return std::isfinite(x) ? x : fallback;
}

// Sanitize bounds based on domain
static inline void cp_sanitize_bounds(double& minVal, double& maxVal, int domain) {
    minVal = cp_sanitize(minVal, 0.001);
    maxVal = cp_sanitize(maxVal, 1000.0);
    
    if (domain == 0) {
        // Log domain: require positive
        if (minVal <= 0) minVal = EPSILON;
        if (maxVal <= 0) maxVal = 1.0;
    }
    
    // Ensure min < max
    if (minVal >= maxVal) {
        double mid = (minVal + maxVal) * 0.5;
        if (mid <= 0 && domain == 0) mid = 1.0;
        minVal = mid * 0.5;
        maxVal = mid * 2.0;
    }
}

// Compute scale in appropriate domain
static inline double cp_compute_scale(double minVal, double maxVal, int domain) {
    double range;
    if (domain == 0) {
        // Log domain
        range = std::abs(std::log2(maxVal) - std::log2(minVal));
    } else {
        // Linear domain
        range = std::abs(maxVal - minVal);
    }
    double scale = range * SCALE_FACTOR;
    return scale > SCALE_MIN ? scale : SCALE_MIN;
}

// Harmonic distance: how far from nearest simple ratio (octave or fifth)
// Input is log2 ratio
// Octaves are at: n (integers)
// Fifths (in all octaves) are at: n + LOG2_FIFTH (i.e., ratios of 3/2 * 2^n)
static inline double harmonicDistance(double logRatio) {
    // Distance to nearest octave
    double nearestOctave = std::round(logRatio);
    double octaveDist = std::abs(logRatio - nearestOctave);
    
    // Distance to nearest fifth (in any octave)
    // Fifths form a single grid: {..., -0.415, 0.585, 1.585, 2.585, ...}
    double nearestFifth = std::round(logRatio - LOG2_FIFTH) + LOG2_FIFTH;
    double fifthDist = std::abs(logRatio - nearestFifth);
    
    return octaveDist < fifthDist ? octaveDist : fifthDist;
}

// Find nearest harmonic target in log2 space, returns log2 of target
// Only considers octaves (n) and fifths (n + LOG2_FIFTH)
static inline double nearestHarmonicTarget(double logIn, double logTarget) {
    double logRatio = logIn - logTarget;
    
    // Nearest octave
    double nearestOctave = std::round(logRatio);
    double octaveDist = std::abs(logRatio - nearestOctave);
    
    // Nearest fifth (in any octave)
    double nearestFifth = std::round(logRatio - LOG2_FIFTH) + LOG2_FIFTH;
    double fifthDist = std::abs(logRatio - nearestFifth);
    
    // Pick the closer one
    double bestOffset = (octaveDist <= fifthDist) ? nearestOctave : nearestFifth;
    
    return logTarget + bestOffset;
}

// ============================================================
// Constructor
// ============================================================

void Coupling_Ctor(Coupling *unit) {
    SETCALC(Coupling_next_k);
    
    // Parse inputs
    double startVal = IN0(0);
    int domain = (int)IN0(4);
    double minVal = IN0(5);
    double maxVal = IN0(6);
    int numTargets = (int)IN0(8);
    
    if (numTargets > MAX_TARGETS) numTargets = MAX_TARGETS;
    if (numTargets < 0) numTargets = 0;
    unit->m_numTargets = numTargets;
    unit->m_domain = domain;
    
    // Sanitize bounds
    cp_sanitize_bounds(minVal, maxVal, domain);
    
    // Clamp startVal
    startVal = cp_sanitize(startVal, (minVal + maxVal) * 0.5);
    if (domain == 0 && startVal <= 0) {
        startVal = std::sqrt(minVal * maxVal);
    }
    startVal = startVal < minVal ? minVal : (startVal > maxVal ? maxVal : startVal);
    
    // Initialize working space value
    if (domain == 0) {
        unit->m_workVal = std::log2(startVal);
    } else {
        unit->m_workVal = startVal;
    }
    
    unit->m_velocity = 0.0;
    unit->m_lastFinite = startVal;
    
    // Output initial value
    OUT0(0) = (float)startVal;
}

// ============================================================
// Control-rate processing
// ============================================================

void Coupling_next_k(Coupling *unit, int nSamples) {
    // Read inputs
    double strength = cp_sanitize(IN0(1), 1.0);
    double inertia = cp_clamp_safe(IN0(2), 0.0, 0.999, 0.5);
    int mode = (int)IN0(3);
    int domain = (int)IN0(4);
    double minD = IN0(5);
    double maxD = IN0(6);
    double boundStrength = cp_sanitize(IN0(7), 1.0);
    int numTargets = unit->m_numTargets;
    
    // Clamp mode to valid range (0-1)
    if (mode < 0) mode = 0;
    if (mode > 1) mode = 1;
    
    // Clamp domain to valid range
    if (domain < 0) domain = 0;
    if (domain > 1) domain = 1;
    
    // Sanitize bounds
    cp_sanitize_bounds(minD, maxD, domain);
    
    // Compute scale for force calculations
    double scale = cp_compute_scale(minD, maxD, domain);
    
    // Working space bounds
    double workMin, workMax;
    if (domain == 0) {
        workMin = std::log2(minD);
        workMax = std::log2(maxD);
    } else {
        workMin = minD;
        workMax = maxD;
    }
    double workMid = (workMin + workMax) * 0.5;
    double mid = (domain == 0) ? std::sqrt(minD * maxD) : (minD + maxD) * 0.5;
    
    double dt = BUFDUR;  // control period
    
    // Get current state
    double workVal = unit->m_workVal;
    double velocity = unit->m_velocity;
    int prevDomain = unit->m_domain;
    
    // Handle domain change: convert workVal to new domain
    if (domain != prevDomain) {
        // Convert current output value to new working space
        double outputVal = unit->m_lastFinite;
        if (domain == 0) {
            // Was linear, now log2
            if (outputVal <= 0) outputVal = mid;
            workVal = std::log2(outputVal);
        } else {
            // Was log2, now linear
            workVal = std::pow(2.0, workVal);
        }
        velocity = 0.0;  // Reset velocity on domain change
        unit->m_domain = domain;
    }
    
    // Recover from NaN/Inf
    if (!std::isfinite(workVal)) {
        // Try to recover from last finite output
        double lastOut = unit->m_lastFinite;
        if (std::isfinite(lastOut)) {
            if (domain == 0) {
                if (lastOut <= 0) lastOut = mid;
                workVal = std::log2(lastOut);
            } else {
                workVal = lastOut;
            }
        } else {
            workVal = workMid;
        }
        velocity = 0.0;
    }
    if (!std::isfinite(velocity)) {
        velocity = 0.0;
    }
    
    // Clamp workVal to working bounds
    workVal = workVal < workMin ? workMin : (workVal > workMax ? workMax : workVal);
    
    // Compute forces in working space
    double totalForce = 0.0;
    
    int targetsStart = 9;
    int weightsStart = 9 + numTargets;
    
    for (int i = 0; i < numTargets; ++i) {
        float target = IN0(targetsStart + i);
        float weight = IN0(weightsStart + i);
        
        target = cp_sanitize(target, mid);
        weight = cp_sanitize(weight, 0.0);
        
        if (std::abs(weight) < 0.0001) continue;
        
        // Skip invalid targets in log domain
        if (domain == 0 && target <= 0) continue;
        
        // Convert target to working space
        double workTarget = (domain == 0) ? std::log2(target) : target;
        double dist, direction, force;
        
        if (mode == 0 && domain == 0) {
            // Harmonic mode (only meaningful in log2 domain)
            double logRatio = workVal - workTarget;
            dist = harmonicDistance(logRatio);
            
            // Direction toward nearest harmonic
            double harmonicTarget = nearestHarmonicTarget(workVal, workTarget);
            double diff = harmonicTarget - workVal;
            direction = (std::abs(diff) > EPSILON) ? (diff > 0 ? 1.0 : -1.0) : 0.0;
            
        } else {
            // Absolute mode (works in either domain)
            dist = std::abs(workVal - workTarget);
            direction = (workTarget > workVal) ? 1.0 : -1.0;
        }
        
        if (weight > 0) {
            // ATTRACT: exponential approach
            force = direction * weight * (1.0 - std::exp(-dist / scale));
        } else {
            // REPEL: inverse distance, capped
            double repelForce = std::abs(weight) / (dist + scale * 0.1);
            repelForce = repelForce > MAX_FORCE ? MAX_FORCE : repelForce;
            force = -direction * repelForce;
        }
        
        totalForce += force;
    }
    
    // Apply overall strength
    totalForce *= strength;
    
    // Bound forces (soft spring in working space, always active)
    if (workVal > workMax) {
        totalForce -= boundStrength * (workVal - workMax);
    }
    if (workVal < workMin) {
        totalForce += boundStrength * (workMin - workVal);
    }
    
    // Cap total force for stability
    totalForce = totalForce > MAX_FORCE ? MAX_FORCE : (totalForce < -MAX_FORCE ? -MAX_FORCE : totalForce);
    
    // Update velocity with inertia
    velocity = velocity * inertia + totalForce * (1.0 - inertia);
    
    // Cap velocity to working space range
    double maxVel = (workMax - workMin);
    velocity = velocity > maxVel ? maxVel : (velocity < -maxVel ? -maxVel : velocity);
    
    // Update working value
    workVal += velocity * dt;
    
    // Clamp working value to bounds
    workVal = workVal < workMin ? workMin : (workVal > workMax ? workMax : workVal);
    
    // Convert back from working space to output value
    double outputVal;
    if (domain == 0) {
        outputVal = std::pow(2.0, workVal);
    } else {
        outputVal = workVal;
    }
    
    // Final NaN-safe clamp
    if (!std::isfinite(outputVal)) {
        outputVal = unit->m_lastFinite;
        if (!std::isfinite(outputVal)) {
            outputVal = mid;
        }
    }
    outputVal = outputVal < minD ? minD : (outputVal > maxD ? maxD : outputVal);
    
    // Update last known finite value
    if (std::isfinite(outputVal)) {
        unit->m_lastFinite = outputVal;
    }
    
    // Store state (in working space)
    unit->m_workVal = workVal;
    unit->m_velocity = velocity;
    
    // Output
    OUT0(0) = (float)outputVal;
}

// ============================================================
// Plugin interface
// ============================================================

PluginLoad(Coupling) {
    ft = inTable;
    DefineSimpleUnit(Coupling);
}
