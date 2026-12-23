// Renders a MIDI file to a WAV file with macOS's own General MIDI synth (the Roland
// GS sounds, close to what the Windows game plays), faster than real time.
// usage: swift render_midi.swift in.mid out.wav
import AVFoundation

let args = CommandLine.arguments
let input = URL(fileURLWithPath: args[1]), output = URL(fileURLWithPath: args[2])
let engine = AVAudioEngine()
let synth = AVAudioUnitMIDIInstrument(audioComponentDescription: AudioComponentDescription(
    componentType: kAudioUnitType_MusicDevice, componentSubType: kAudioUnitSubType_DLSSynth,
    componentManufacturer: kAudioUnitManufacturer_Apple, componentFlags: 0, componentFlagsMask: 0))
engine.attach(synth)
engine.connect(synth, to: engine.mainMixerNode, format: nil)
let format = AVAudioFormat(standardFormatWithSampleRate: 44100, channels: 2)!
try engine.enableManualRenderingMode(.offline, format: format, maximumFrameCount: 4096)
let sequencer = AVAudioSequencer(audioEngine: engine)
try sequencer.load(from: input, options: [])
for track in sequencer.tracks { track.destinationAudioUnit = synth }
let seconds = sequencer.tracks.map { sequencer.seconds(forBeats: $0.lengthInBeats) }.max() ?? 0
try engine.start()
sequencer.prepareToPlay()
try sequencer.start()
var file: AVAudioFile? = try AVAudioFile(forWriting: output, settings: format.settings)
let buffer = AVAudioPCMBuffer(pcmFormat: engine.manualRenderingFormat, frameCapacity: 4096)!
let total = AVAudioFramePosition((seconds + 2) * 44100) // room for the last notes
while engine.manualRenderingSampleTime < total {
    let n = AVAudioFrameCount(min(4096, total - engine.manualRenderingSampleTime))
    if try engine.renderOffline(n, to: buffer) != .success { break }
    try file!.write(from: buffer)
}
file = nil // closes the file: only then is its length written
print(String(format: "%.1f s rendered", seconds))
