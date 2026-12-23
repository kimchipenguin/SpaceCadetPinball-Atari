// Port: the original plays PINBALL.MID through SDL_mixer. Here the platform plays
// it out of the MIDI port (plat_music_*, atari/midi_out.cpp) to an external synth.
// The control logic (play_track, music_play/stop on pause) is the original's;
// 3D Pinball has one track, which loops.
#include "pch.h"
#include "midi.h"

#include "options.h"
#include "pb.h"
#include "plat.h"

std::vector<Mix_Music*> midi::LoadedTracks{};
Mix_Music* midi::track1, * midi::track2, * midi::track3;
MidiTracks midi::active_track, midi::NextTrack;
int midi::Volume = MIX_MAX_VOLUME;
bool midi::IsPlaying = false, midi::MixOpen = false;
bool midi::fileLoaded = false, midi::midiLoaded = false;

namespace
{
	char trackMarker; // stands for the loaded track (the data stays in the platform)
}

void midi::music_play()
{
	if (!IsPlaying)
	{
		IsPlaying = true;
		play_track(NextTrack, true);
		NextTrack = MidiTracks::None;
	}
}

void midi::music_stop()
{
	if (IsPlaying)
	{
		IsPlaying = false;
		NextTrack = active_track;
		StopPlayback();
	}
}

void midi::StopPlayback()
{
	if (active_track != MidiTracks::None)
	{
		plat_music_stop();
		plat_stream_stop();
		active_track = MidiTracks::None;
	}
}

int midi::music_init(bool mixOpen, int volume)
{
	MixOpen = mixOpen; // Port: not needed, the MIDI port works without DMA sound
	Volume = volume;
	active_track = NextTrack = MidiTracks::None;
	IsPlaying = false;
	track1 = track2 = track3 = nullptr;
	if (!pb::FullTiltMode)
	{
		// A sound file needs DMA sound; the MIDI file needs nothing.
		fileLoaded = mixOpen && plat_stream_open(pb::make_path_name("PINBALL.WAV").c_str(), volume);
		track1 = load_track("PINBALL");
		midiLoaded = track1 != nullptr;
		if (!track1 && fileLoaded)
			track1 = reinterpret_cast<Mix_Music*>(&trackMarker);
	}
	return track1 != nullptr;
}

void midi::music_shutdown()
{
	music_stop();
	plat_music_close();
	plat_stream_close();
	fileLoaded = false;
	active_track = MidiTracks::None;
	LoadedTracks.clear();
}

void midi::SetVolume(int volume)
{
	Volume = volume;
}

bool midi::play_track(MidiTracks track, bool replay)
{
	auto midi = TrackToMidi(track);
	if (!midi || (!replay && active_track == track))
		return false;

	StopPlayback();

	if (!IsPlaying)
	{
		NextTrack = track;
		return false;
	}

	if (UsesFile())
		plat_stream_play();
	else
		plat_music_play();
	active_track = track;
	return true;
}

bool midi::UsesFile()
{
	return fileLoaded && (!options::Options.MusicMidi || !midiLoaded);
}

void midi::SetMidiOutput(bool midiPort)
{
	bool playing = IsPlaying;
	music_stop();
	options::Options.MusicMidi = midiPort;
	if (playing)
		music_play();
}

MidiTracks midi::get_active_track()
{
	if (!IsPlaying)
		return NextTrack;
	return active_track;
}

Mix_Music* midi::load_track(std::string fileName)
{
	if (pb::quickFlag)
		return nullptr;
	auto audio = load_track_sub(fileName, true);
	if (audio)
		LoadedTracks.push_back(audio);
	return audio;
}

Mix_Music* midi::load_track_sub(std::string fileName, bool isMidi)
{
	if (!isMidi)
		return nullptr;
	auto file = fopen(pb::make_path_name(fileName + ".MID").c_str(), "rb");
	if (!file)
		return nullptr;
	std::vector<uint8_t> data;
	uint8_t buf[4096];
	size_t n;
	while ((n = fread(buf, 1, sizeof buf, file)) > 0)
		data.insert(data.end(), buf, buf + n);
	fclose(file);
	if (!plat_music_load(data.data(), static_cast<long>(data.size())))
		return nullptr;
	return reinterpret_cast<Mix_Music*>(&trackMarker);
}

Mix_Music* midi::TrackToMidi(MidiTracks track)
{
	switch (track)
	{
	case MidiTracks::Track1: return track1;
	case MidiTracks::Track2: return track2;
	case MidiTracks::Track3: return track3;
	default: return nullptr;
	}
}

std::vector<uint8_t>* midi::MdsToMidi(std::string file)
{
	return nullptr;
}
