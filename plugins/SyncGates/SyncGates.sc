SyncGates : MultiOutUGen {
    // Coupled on/off gate generator with Kuramoto-style phase coupling.
    // Creates polyrhythmic patterns that can transition between
    // independent and synchronized states.
    
    *ar {
        arg n = 4,
            rates = 1,
            width = 0.5,
            coupling = 0,
            attack = 0.01,
            decay = 0.01;
        
        rates = rates.asArray.wrapExtend(n);
        width = width.asArray.wrapExtend(n);
        coupling = coupling.asArray.wrapExtend(n);
        
        ^this.multiNew('audio', n, attack, decay, *(rates ++ width ++ coupling))
    }
    
    *kr {
        arg n = 4,
            rates = 1,
            width = 0.5,
            coupling = 0,
            attack = 0.01,
            decay = 0.01;
        
        rates = rates.asArray.wrapExtend(n);
        width = width.asArray.wrapExtend(n);
        coupling = coupling.asArray.wrapExtend(n);
        
        ^this.multiNew('control', n, attack, decay, *(rates ++ width ++ coupling))
    }
    
    init { arg ... theInputs;
        var n = theInputs[0].asInteger;
        inputs = theInputs;
        if (n < 1) { n = 1 };
        if (n > 32) { n = 32 };
        ^this.initOutputs(n, rate);
    }
    
    checkInputs {
        if (inputs[0].rate != 'scalar') {
            ^"n (number of gates) must be a scalar (integer)";
        };
        ^this.checkValidInputs
    }
}
