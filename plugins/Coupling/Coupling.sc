Coupling : UGen {
    // Adaptive attraction/repulsion for multi-agent coordination
    //
    // A stateful UGen that computes forces between a value and targets.
    // Enables niche-finding, harmonic attraction, and adaptive coupling.
    //
    // Weights:
    //   positive = attraction (move toward target)
    //   negative = repulsion (move away, find niches)
    //   zero = ignore this target
    //
    // Domain (coordinate system):
    //   \log2 (0) = log-frequency space (good for pitch Hz, tempo, rhythm)
    //   \linear (1) = linear space (good for pan, mix, generic 0-1 params)
    //
    // Mode (what to attract/repel to):
    //   \harmonic (0) = snap to octaves/fifths (in log2 domain)
    //   \absolute (1) = snap to exact value
    //
    // Stateful: maintains internal value and velocity for smooth motion.
    
    *kr {
        arg startVal = 440,       // initial value
            targets = #[],        // array of target values
            weights = #[],        // per-target weights (+ attract, - repel)
            strength = 1.0,       // overall force multiplier
            inertia = 0.5,        // 0 = instant, 0.99 = very sluggish
            mode = \harmonic,     // \harmonic or \absolute
            domain = \log2,       // \log2 or \linear
            minVal = 20,          // lower bound
            maxVal = 20000,       // upper bound
            boundStrength = 1.0;  // how hard bounds push back
        
        var numTargets, modeInt, domainInt;
        
        targets = targets.asArray;
        weights = weights.asArray;
        numTargets = targets.size;
        
        // Extend weights to match targets if needed
        if (weights.size < numTargets) {
            weights = weights.wrapExtend(numTargets);
        };
        // Truncate weights if too long
        if (weights.size > numTargets) {
            weights = weights[0..numTargets-1];
        };
        
        // Convert symbols to integers
        modeInt = switch(mode,
            \harmonic, { 0 },
            \absolute, { 1 },
            { mode.asInteger }  // allow raw integers too
        );
        
        domainInt = switch(domain,
            \log2, { 0 },
            \linear, { 1 },
            { domain.asInteger }
        );
        
        ^this.multiNew('control', startVal, strength, inertia, modeInt, domainInt,
            minVal, maxVal, boundStrength, numTargets, *(targets ++ weights))
    }
    
    checkInputs {
        ^this.checkValidInputs
    }
}
