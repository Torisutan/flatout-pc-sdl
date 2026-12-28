// The sound card, by SDL. That of the PSP is in port/psp/Voices.cpp.
#ifndef __PSP__
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "floats.h"
#include "Port.h"

static SDL_AudioStream *s_stream;
static MixFunction s_mix;

static void SDLCALL Fill(void *, SDL_AudioStream *stream, int needed, int)
{
	static std::vector<MixSample> &buffer = *new std::vector<MixSample>;	// this thread also runs while the program ends
	AllowAllFloats();
	int count = needed / (2 * (int)sizeof(MixSample));
	if (count <= 0)
		return;
	buffer.resize(count * 2);
	s_mix(&buffer[0], count);
	SDL_PutAudioStreamData(stream, &buffer[0], count * 2 * sizeof(MixSample));
}

static std::vector<std::string> s_names;
static std::vector<SDL_AudioDeviceID> s_devices;

int CountSoundDevices()
{
	if (s_names.empty())
	{
		s_names.push_back("Primary Sound Driver");		// as in the settings that the original saves
		s_devices.push_back(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
		int count = 0;
		SDL_AudioDeviceID *devices = !IsReplay() && SDL_InitSubSystem(SDL_INIT_AUDIO) ? SDL_GetAudioPlaybackDevices(&count) : NULL;
		for (int i = 0; i < count; i++)
		{
			const char *name = SDL_GetAudioDeviceName(devices[i]);
			s_names.push_back(std::string(name ? name : "?").substr(0, 79));		// the settings have room for 80
			s_devices.push_back(devices[i]);
		}
		SDL_free(devices);
	}
	return (int)s_names.size();
}
const char *GetSoundDeviceName(int device) { return device >= 0 && device < CountSoundDevices() ? s_names[device].c_str() : ""; }

bool OpenSoundDevice(int frequency, MixFunction mix, int device)
{
	SDL_AudioSpec format = { sizeof(MixSample) == 2 ? SDL_AUDIO_S16 : SDL_AUDIO_F32, 2, frequency };
	s_mix = mix;
	if (SDL_InitSubSystem(SDL_INIT_AUDIO))
		s_stream = SDL_OpenAudioDeviceStream(device > 0 && device < CountSoundDevices() ? s_devices[device] : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, Fill, NULL);
	if (!s_stream)
	{
		fprintf(stderr, "no sound: %s\n", SDL_GetError());
		return false;
	}
	SDL_ResumeAudioStreamDevice(s_stream);
	return true;
}

void CloseSoundDevice()
{
	SDL_DestroyAudioStream(s_stream);
	s_stream = NULL;
}
#endif
