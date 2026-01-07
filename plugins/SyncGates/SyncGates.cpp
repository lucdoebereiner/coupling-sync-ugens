/*
    SyncGates - Coupled On/Off Gate Generator
    
    Multiple gate oscillators with Kuramoto-style phase coupling.
    Creates rhythmic on/off patterns with controllable synchronization.
    
    When coupling = 0: fully independent, polyrhythmic
    When coupling = 1: fully synchronized, all gates toggle together
    
    Each voice has:
    - Its own rate (Hz)
    - Its own width (duty cycle)
    - Its own coupling strength
    - Exponential attack and decay smoothing
    
    Outputs: n channels of gate signals [0, 1]
    
    Input layout:
    0: n                      - number of voices (scalar, 1-32)
    1: attack                 - attack time in seconds
    2: decay                  - decay time in seconds
    3..3+n-1: rates           - per-voice rates in Hz
    3+n..3+2n-1: widths       - per-voice duty cycles [0-1]
    3+2n..3+3n-1: couplings   - per-voice coupling strengths [0-1]
*/

#include "SC_PlugIn.h"
#include <cmath>

static InterfaceTable *ft;

static const double TWOPI = 6.283185307179586;
static const int MAX_GATES = 32;

// ============================================================
// Helper functions
// ============================================================

static inline float sg_clampf(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline float sg_sanitize(float x) {
    return std::isfinite(x) ? x : 0.0f;
}

// ============================================================
// SyncGates Unit struct
// ============================================================

struct SyncGates : public Unit {
    int m_numGates;
    double m_phases[MAX_GATES];
    float m_ramp[MAX_GATES];      // linear ramp [0-1], squared for output
    
    double m_sampleRate;
    double m_sampleDur;
};

extern "C" {
    void SyncGates_Ctor(SyncGates *unit);
    void SyncGates_next(SyncGates *unit, int nSamples);
}

// ============================================================
// Constructor
// ============================================================

void SyncGates_Ctor(SyncGates *unit) {
    unit->m_sampleRate = SAMPLERATE;
    unit->m_sampleDur = SAMPLEDUR;
    
    int n = (int)ZIN0(0);
    if (n < 1) n = 1;
    if (n > MAX_GATES) n = MAX_GATES;
    unit->m_numGates = n;
    
    // Initialize phases spread evenly
    for (int i = 0; i < MAX_GATES; ++i) {
        unit->m_phases[i] = (double)i / (double)n;
        unit->m_ramp[i] = 0.0f;
    }
    
    SETCALC(SyncGates_next);
    SyncGates_next(unit, 1);
}

// ============================================================
// DSP calculation
// ============================================================

void SyncGates_next(SyncGates *unit, int nSamples) {
    int numGates = unit->m_numGates;
    
    // Common inputs
    float *attackIn = IN(1);
    float *decayIn = IN(2);
    
    int attackInRate = INRATE(1);
    int decayInRate = INRATE(2);
    
    // Input layout indices
    int ratesStart = 3;
    int widthsStart = 3 + numGates;
    int couplingsStart = 3 + 2 * numGates;
    
    double sampleDur = unit->m_sampleDur;
    
    for (int i = 0; i < nSamples; ++i) {
        float attack = (attackInRate == calc_FullRate) ? attackIn[i] : attackIn[0];
        float decay = (decayInRate == calc_FullRate) ? decayIn[i] : decayIn[0];
        
        attack = sg_clampf(sg_sanitize(attack), 0.0f, 10.0f);
        decay = sg_clampf(sg_sanitize(decay), 0.0f, 10.0f);
        
        // Linear ramp rates for attack/decay
        // We'll ramp a linear value, then square it for perceptual curve
        // Attack: linear ramp up, squared = convex (slow start, fast finish)
        // Decay: linear ramp down, squared = concave (fast start, slow finish)
        float attackRate = (attack > 0.0001f) ? (float)(sampleDur / attack) : 1.0f;
        float decayRate = (decay > 0.0001f) ? (float)(sampleDur / decay) : 1.0f;
        
        // Calculate mean phase (circular mean)
        double sinSum = 0.0, cosSum = 0.0;
        for (int v = 0; v < numGates; ++v) {
            sinSum += std::sin(TWOPI * unit->m_phases[v]);
            cosSum += std::cos(TWOPI * unit->m_phases[v]);
        }
        double meanPhase = std::atan2(sinSum, cosSum) / TWOPI;
        if (meanPhase < 0.0) meanPhase += 1.0;
        
        // Update each voice
        for (int v = 0; v < numGates; ++v) {
            // Get per-voice rate
            float *rateIn = IN(ratesStart + v);
            int rateRate = INRATE(ratesStart + v);
            float rate = (rateRate == calc_FullRate) ? rateIn[i] : rateIn[0];
            rate = sg_sanitize(rate);
            if (rate < 0.001f) rate = 0.001f;
            if (rate > 1000.0f) rate = 1000.0f;
            
            // Get per-voice width
            float *widthIn = IN(widthsStart + v);
            int widthRate = INRATE(widthsStart + v);
            float width = (widthRate == calc_FullRate) ? widthIn[i] : widthIn[0];
            width = sg_clampf(sg_sanitize(width), 0.0f, 1.0f);
            
            // Get per-voice coupling
            float *couplingIn = IN(couplingsStart + v);
            int couplingRate = INRATE(couplingsStart + v);
            float coupling = (couplingRate == calc_FullRate) ? couplingIn[i] : couplingIn[0];
            coupling = sg_clampf(sg_sanitize(coupling), 0.0f, 1.0f);
            
            double phase = unit->m_phases[v];
            double phaseInc = rate * sampleDur;
            
            // Kuramoto coupling toward mean phase
            // Coupling force is frequency-independent (operates in phase/second)
            if (coupling > 0.0001f && numGates > 1) {
                double phaseDiff = meanPhase - phase;
                if (phaseDiff > 0.5) phaseDiff -= 1.0;
                if (phaseDiff < -0.5) phaseDiff += 1.0;
                
                double couplingForce = coupling * std::sin(TWOPI * phaseDiff);
                phaseInc += couplingForce * sampleDur;
            }
            
            phase += phaseInc;
            
            if (phase >= 1.0) phase -= std::floor(phase);
            if (phase < 0.0) phase += 1.0 - std::floor(phase);
            
            unit->m_phases[v] = phase;
            
            // Raw gate signal
            // width >= 1 means always on, width <= 0 means always off
            float gate;
            if (width >= 1.0f) {
                gate = 1.0f;
            } else if (width <= 0.0f) {
                gate = 0.0f;
            } else {
                gate = (phase < width) ? 1.0f : 0.0f;
            }
            
            // Linear ramp with squaring for perceptual curves
            // Attack: linear up -> squared = convex (slow quiet, fast loud)
            // Decay: linear down -> squared = concave (fast loud, slow quiet)
            float ramp = unit->m_ramp[v];
            if (gate > 0.5f) {
                // Attack: ramp up linearly
                ramp += attackRate;
                if (ramp > 1.0f) ramp = 1.0f;
            } else {
                // Decay: ramp down linearly
                ramp -= decayRate;
                if (ramp < 0.0f) ramp = 0.0f;
            }
            unit->m_ramp[v] = ramp;
            
            // Square for perceptual curve
            OUT(v)[i] = ramp * ramp;
        }
        
        // Zero unused outputs
        for (int v = numGates; v < (int)unit->mNumOutputs; ++v) {
            OUT(v)[i] = 0.0f;
        }
    }
}

// ============================================================
// Plugin interface
// ============================================================

PluginLoad(SyncGates) {
    ft = inTable;
    DefineSimpleUnit(SyncGates);
}
