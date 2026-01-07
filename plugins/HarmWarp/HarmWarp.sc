/*
    HarmWarp - Harmonic Frequency Attractor UGen
    
    Warps frequency space so that harmonics become "attractive" -
    frequencies near harmonic ratios are pulled toward them.
    
    Arguments:
        freq        - Input frequency to warp (can be audio or control rate)
        fundamental - Reference fundamental frequency (Hz)
        n           - Highest odd harmonic to include (1-32)
                      Only odd harmonics are used (1,3,5,7,9...)
                      since even harmonics duplicate lower ones.
        strength    - Attraction strength (0-1): 0 = no warping, 1 = full pull
        curveType   - Shape of attraction curve:
                      0 = Plateau (flat zones with smooth edges)
                      1 = Gaussian (exponential falloff)
                      2 = Cosine (raised cosine, smooth)
                      3 = Quartic (sharper plateau edges)
        minFreq     - Minimum frequency for harmonic grid (Hz)
        maxFreq     - Maximum frequency for harmonic grid (Hz)
        trig        - Gate signal (default 1):
                      > 0 = update continuously
                      <= 0 = hold last value (sample-and-hold)
    
    Examples:
    
    // Basic usage - pull frequencies toward harmonics of 100Hz
    { HarmWarp.ar(SinOsc.ar(0.1).range(80, 800), 100, 7, 0.5) }.plot(1);
    
    // With audio-rate frequency input
    {
        var freq = LFSaw.ar(0.5).range(100, 1000);
        var warped = HarmWarp.ar(freq, 200, 5, 0.8, 2);
        SinOsc.ar(warped) * 0.2
    }.play;
    
    // Triggered mode for pitch quantization
    {
        var freq = MouseX.kr(100, 1000, 1);
        var trig = Impulse.kr(10);
        var warped = HarmWarp.kr(freq, 200, 7, 0.9, 0, 50, 5000, trig);
        SinOsc.ar(warped) * 0.2
    }.play;
    
    // Compare original vs warped
    {
        var freq = LFSaw.ar(0.2).exprange(100, 800);
        var warped = HarmWarp.ar(freq, 200, 3, 0.7); // only octaves + fifths
        [SinOsc.ar(freq), SinOsc.ar(warped)] * 0.2
    }.play;
*/

HarmWarp : UGen {
    
    *ar { |freq, fundamental = 440, n = 7, strength = 0.5, curveType = 0, 
           minFreq = 20, maxFreq = 20000, trig = 1|
        ^this.multiNew('audio', freq, fundamental, n, strength, curveType, 
                       minFreq, maxFreq, trig)
    }
    
    *kr { |freq, fundamental = 440, n = 7, strength = 0.5, curveType = 0,
           minFreq = 20, maxFreq = 20000, trig = 1|
        ^this.multiNew('control', freq, fundamental, n, strength, curveType,
                       minFreq, maxFreq, trig)
    }
    
    checkInputs {
        // freq (input 0) can be audio or control rate
        // all other inputs should be control rate or scalar
        if(rate == 'audio') {
            if(inputs[0].rate != 'audio' and: { inputs[0].rate != 'control' }) {
                ^"freq input must be audio or control rate"
            };
            // For ar, other inputs can be kr or ir - SC handles conversion
            ^this.checkValidInputs
        };
        ^this.checkValidInputs
    }
}
