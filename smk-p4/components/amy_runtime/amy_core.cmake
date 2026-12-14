# AMY sources and DSP settings shared by ESP-IDF and the offline lab.
set(p4my_amy_sources
    "${AMY_SRC_DIR}/amy.c"
    "${AMY_SRC_DIR}/api.c"
    "${AMY_SRC_DIR}/algorithms.c"
    "${AMY_SRC_DIR}/oscillators.c"
    "${AMY_SRC_DIR}/filters.c"
    "${AMY_SRC_DIR}/envelope.c"
    "${AMY_SRC_DIR}/pcm.c"
    "${AMY_SRC_DIR}/patches.c"
    "${AMY_SRC_DIR}/delay.c"
    "${AMY_SRC_DIR}/instrument.c"
    "${AMY_SRC_DIR}/interp_partials.c"
    "${AMY_SRC_DIR}/log2_exp2.c"
    "${AMY_SRC_DIR}/parse.c"
    "${AMY_SRC_DIR}/sequencer.c"
    "${AMY_SRC_DIR}/custom.c"
    "${AMY_SRC_DIR}/examples.c"
    "${AMY_SRC_DIR}/midi_mappings.c"
    "${AMY_SRC_DIR}/amy_midi.c"
    "${AMY_SRC_DIR}/transfer.c"
    "${AMY_SRC_DIR}/cv_trigger.c"
)
set(p4my_amy_definitions
    AMY_SAMPLE_RATE=48000 AMY_BLOCK_SIZE=256 BLOCK_SIZE_BITS=8
    AMY_NO_MINIAUDIO AMY_PATCH_CHECKED_RESOURCE_ADMISSION=1
    AMY_EXCLUSIVE_FM_PHASE_RESTART=1
)
