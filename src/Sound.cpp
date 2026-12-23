// Port: sound effects through the platform mixer (plat.h) instead of SDL_mixer.
#include "pch.h"
#include "options.h"
#include "Sound.h"
#include "maths.h"
#include "plat.h"

int Sound::num_channels;
bool Sound::enabled_flag = false;
std::vector<ChannelInfo> Sound::Channels{};
int Sound::Volume = MIX_MAX_VOLUME;
bool Sound::MixOpen = false;

void Sound::Init(bool mixOpen, int channels, bool enableFlag, int volume)
{
	MixOpen = mixOpen;
	Volume = volume;
	SetChannels(channels);
	Enable(enableFlag);
}

void Sound::Enable(bool enableFlag)
{
	enabled_flag = enableFlag;
	if (MixOpen && !enableFlag)
		plat_sound_stop(-1);
}

void Sound::Activate()
{
	if (MixOpen)
		plat_sound_pause(false);
}

void Sound::Deactivate()
{
	if (MixOpen)
		plat_sound_pause(true);
}

void Sound::Close()
{
	Enable(false);
	Channels.clear();
}

void Sound::PlaySound(Mix_Chunk* wavePtr, int time, TPinballComponent* soundSource, const char* info)
{
	if (!MixOpen || !wavePtr || !enabled_flag)
		return;

	// Free channel, or else the one started longest ago.
	int channel = -1;
	for (int i = 0; i < num_channels; i++)
	{
		if (!plat_sound_channel_busy(i))
		{
			channel = i;
			break;
		}
	}
	if (channel < 0)
	{
		auto cmp = [](const ChannelInfo& a, const ChannelInfo& b)
		{
			return a.TimeStamp < b.TimeStamp;
		};
		auto min = std::min_element(Channels.begin(), Channels.end(), cmp);
		channel = static_cast<int>(std::distance(Channels.begin(), min));
	}

	Channels[channel].TimeStamp = time;
	int volume = Volume, pan = 0;
	if (options::Options.SoundStereo)
	{
		// Same model as the original (SDL Mix_SetPosition): the listener sits at the
		// bottom centre of the table, half a table above it.
		vector3 soundPos{};
		if (soundSource)
		{
			auto soundPos2D = soundSource->get_coordinates();
			soundPos = {soundPos2D.X, soundPos2D.Y, 0.0f};
		}
		else
		{
			soundPos = {0.5f, 1.0f, 0.0f};
		}
		Channels[channel].Position = soundPos;

		vector3 playerPos = {0.5f, 0.0f, 0.5f};
		auto soundDir = maths::vector_sub(soundPos, playerPos);
		auto angle = atan2f(soundDir.X, soundDir.Y);
		pan = static_cast<int>(sinf(angle) * 127.0f);

		// SDL lowers the volume by distance/255; distance is 100 * length here.
		auto distance = static_cast<int>(100.0f * maths::magnitude(soundDir));
		volume = volume * (255 - std::min(distance, 255)) / 255;
	}
	plat_sound_play(channel, wavePtr, volume, pan);
}

uint32_t Sound::LoadUs; // Port: total time spent loading samples

Mix_Chunk* Sound::LoadWaveFile(const std::string& lpName)
{
	if (!MixOpen)
		return nullptr;
	struct Timer
	{
		uint32_t t0 = plat_time_us();
		~Timer() { Sound::LoadUs += plat_time_us() - t0; }
	} timer;

	auto file = fopenu(lpName.c_str(), "rb");
	if (!file)
		return nullptr;

	// Walk the RIFF chunks: need 8-bit unsigned or 16-bit signed mono PCM.
	uint8_t head[12];
	Mix_Chunk* chunk = nullptr;
	unsigned rate = 0, bits = 0, channels = 0;
	if (fread(head, 1, 12, file) == 12 && !memcmp(head, "RIFF", 4) && !memcmp(head + 8, "WAVE", 4))
	{
		uint8_t ch[8];
		while (fread(ch, 1, 8, file) == 8)
		{
			auto size = le32(ch + 4);
			if (!memcmp(ch, "fmt ", 4))
			{
				uint8_t fmt[16];
				if (size < 16 || fread(fmt, 1, 16, file) != 16)
					break;
				channels = le16(fmt + 2);
				rate = le32(fmt + 4);
				bits = le16(fmt + 14);
				fseek(file, (size - 16 + 1) & ~1u, SEEK_CUR);
			}
			else if (!memcmp(ch, "data", 4))
			{
				if (!rate || !channels || (bits != 8 && bits != 16))
					break;
				auto frameBytes = channels * bits / 8;
				auto frames = size / frameBytes;
				chunk = new Mix_Chunk;
				chunk->rate = rate;
				if (bits == 8 && channels == 1)
				{
					// The usual case: read straight into the sample.
					chunk->data = new uint8_t[frames ? frames : 1];
					chunk->length = static_cast<uint32_t>(fread(chunk->data, 1, frames, file));
				}
				else
				{
					auto raw = new uint8_t[size];
					frames = static_cast<unsigned>(fread(raw, 1, size, file)) / frameBytes;
					chunk->data = new uint8_t[frames ? frames : 1];
					chunk->length = frames;
					for (unsigned i = 0; i < frames; i++)
					{
						// First channel only, as unsigned 8 bits.
						auto src = raw + i * frameBytes;
						chunk->data[i] = bits == 8 ? src[0] : static_cast<uint8_t>((le16(src) >> 8) ^ 0x80);
					}
					delete[] raw;
				}
				break;
			}
			else
			{
				fseek(file, (size + 1) & ~1u, SEEK_CUR);
			}
		}
	}
	fclose(file);
	return chunk;
}

void Sound::FreeSound(Mix_Chunk* wave)
{
	if (wave)
	{
		plat_sound_stop(-1);
		delete[] wave->data;
		delete wave;
	}
}

void Sound::SetChannels(int channels)
{
	if (channels <= 0 || channels > PLAT_SOUND_CHANNELS)
		channels = PLAT_SOUND_CHANNELS;

	num_channels = channels;
	Channels.resize(num_channels);
	SetVolume(Volume);
}

void Sound::SetVolume(int volume)
{
	Volume = volume;
}
