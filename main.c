#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#define CHANNELS 2
#define SAMPLE_RATE 48000
#define FORMAT ma_format_f32

typedef struct {
    ma_device device;
    ma_loshelf2 loshelf;
    float gain_linear;
} AudioContext;

float db_to_linear(float db) {
    return powf(10.0f, db / 20.0f);
}

void audio_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    AudioContext* pContext = (AudioContext*)pDevice->pUserData;
    const float* pInputF32 = (const float*)pInput;
    float* pOutputF32 = (float*)pOutput;

    MA_COPY_MEMORY(pOutputF32, pInputF32, frameCount * ma_get_bytes_per_frame(FORMAT, CHANNELS));

    ma_loshelf2_process_pcm_frames(&pContext->loshelf, pOutputF32, pOutputF32, frameCount);

    for (ma_uint32 i = 0; i < frameCount * CHANNELS; i++) {
        pOutputF32[i] = tanhf(pOutputF32[i] * pContext->gain_linear);
    }
}

ma_bool32 find_device_by_name(ma_context* pContext, ma_device_type deviceType,
                              const char* targetName, ma_device_id* pDeviceId) {
    ma_result result;
    ma_device_info* pPlaybackDevices;
    ma_uint32 playbackDeviceCount;
    ma_device_info* pCaptureDevices;
    ma_uint32 captureDeviceCount;

    result = ma_context_get_devices(pContext, &pPlaybackDevices, &playbackDeviceCount,
                                   &pCaptureDevices, &captureDeviceCount);
    if (result != MA_SUCCESS) {
        return MA_FALSE;
    }

    ma_device_info* pDevices = (deviceType == ma_device_type_playback) ?
                                pPlaybackDevices : pCaptureDevices;
    ma_uint32 deviceCount = (deviceType == ma_device_type_playback) ?
                            playbackDeviceCount : captureDeviceCount;

    for (ma_uint32 i = 0; i < deviceCount; i++) {
        if (strstr(pDevices[i].name, targetName) != NULL) {
            *pDeviceId = pDevices[i].id;
            printf("Found %s device: %s\n",
                   (deviceType == ma_device_type_playback) ? "output" : "input",
                   pDevices[i].name);
            return MA_TRUE;
        }
    }

    return MA_FALSE;
}

int main(int argc, char* argv[]) {
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <gain_in_dB> <low_shelf_freq_in_Hz> <low_shelf_gain_in_dB>\n", argv[0]);
        fprintf(stderr, "Example: %s 6.0 200 3.0 # Increase gain by 6dB, boost lows under 200Hz by 3dB\n", argv[0]);
        return 1;
    }

    float gain_db = atof(argv[1]);
    if (gain_db < -60.0f || gain_db > 60.0f) {
        fprintf(stderr, "Error: Gain must be between -60 and 60 dB\n");
        return 1;
    }

    float low_shelf_freq = atof(argv[2]);
    if (low_shelf_freq < 20.0f || low_shelf_freq > 20000.0f) {
        fprintf(stderr, "Error: Low shelf frequency must be between 20 and 20000 Hz\n");
        return 1;
    }

    float low_shelf_gain_db = atof(argv[3]);
    if (low_shelf_gain_db < -60.0f || low_shelf_gain_db > 60.0f) {
        fprintf(stderr, "Error: Gain must be between -60 and 60 dB\n");
        return 1;
    }

    ma_result result;
    ma_context context;
    AudioContext audioContext;

    ma_loshelf2_config loshelf_config = ma_loshelf2_config_init(
        FORMAT,
        CHANNELS,
        SAMPLE_RATE,
        low_shelf_gain_db,
        0.7071, // Shelf slope (Q factor)
        low_shelf_freq
    );

    ma_result loshelf_result = ma_loshelf2_init(&loshelf_config, NULL, &audioContext.loshelf);
    if (loshelf_result != MA_SUCCESS) {
        fprintf(stderr, "Failed to initialize loshelf filter: %s\n", ma_result_description(loshelf_result));
        return 1;
    }

    audioContext.gain_linear = db_to_linear(gain_db);
    printf("Gain: %.1f dB (linear: %.3f)\n", gain_db, audioContext.gain_linear);

    result = ma_context_init(NULL, 0, NULL, &context);
    if (result != MA_SUCCESS) {
        fprintf(stderr, "Failed to initialize context: %s\n", ma_result_description(result));
        return 1;
    }

    ma_device_id inputDeviceId, outputDeviceId;
    if (!find_device_by_name(&context, ma_device_type_capture, "ZOOM H2essential", &inputDeviceId)) {
        fprintf(stderr, "Error: Could not find input device 'ZOOM H2essential'\n");
        ma_context_uninit(&context);
        return 1;
    }

    if (!find_device_by_name(&context, ma_device_type_playback, "BlackHole 2ch", &outputDeviceId)) {
        fprintf(stderr, "Error: Could not find output device 'BlackHole 2ch'\n");
        ma_context_uninit(&context);
        return 1;
    }

    ma_device_config config = ma_device_config_init(ma_device_type_duplex);
    config.capture.pDeviceID = &inputDeviceId;
    config.capture.format = FORMAT;
    config.capture.channels = CHANNELS;
    config.playback.pDeviceID = &outputDeviceId;
    config.playback.format = FORMAT;
    config.playback.channels = CHANNELS;
    config.sampleRate = SAMPLE_RATE;
    config.dataCallback = audio_callback;
    config.pUserData = &audioContext;

    result = ma_device_init(&context, &config, &audioContext.device);
    if (result != MA_SUCCESS) {
        fprintf(stderr, "Failed to initialize device: %s\n", ma_result_description(result));
        ma_loshelf2_uninit(&audioContext.loshelf, NULL);
        ma_context_uninit(&context);
        return 1;
    }

    result = ma_device_start(&audioContext.device);
    if (result != MA_SUCCESS) {
        fprintf(stderr, "Failed to start device: %s\n", ma_result_description(result));
        ma_loshelf2_uninit(&audioContext.loshelf, NULL);
        ma_device_uninit(&audioContext.device);
        ma_context_uninit(&context);
        return 1;
    }

    printf("Audio routing active. Press Enter to stop...\n");
    getchar();

    ma_loshelf2_uninit(&audioContext.loshelf, NULL);
    ma_device_uninit(&audioContext.device);
    ma_context_uninit(&context);

    return 0;
}
