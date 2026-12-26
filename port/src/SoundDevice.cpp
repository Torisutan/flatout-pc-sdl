// The sound card, by SDL.
#include <SDL3/SDL.h>
#include <stdio.h>
#include <vector>
#include "Port.h"

static SDL_AudioStream *s_stream;
static MixFunction s_mix;

static void SDLCALL Fill(void *, SDL_AudioStream *stream, int needed, int)
{
	static std::vector<float> buffer;
	int count = needed / (2 * (int)sizeof(float));
	if (count <= 0)
		return;
	buffer.resize(count * 2);
	s_mix(&buffer[0], count);
	SDL_PutAudioStreamData(stream, &buffer[0], count * 2 * sizeof(float));
}

bool OpenSoundDevice(int frequency, MixFunction mix)
{
	SDL_AudioSpec format = { SDL_AUDIO_F32, 2, frequency };
	s_mix = mix;
	if (SDL_InitSubSystem(SDL_INIT_AUDIO))
		s_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, Fill, NULL);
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
