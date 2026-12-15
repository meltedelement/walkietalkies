/**
 * loopback_test - build step 1b. Done when speech into the mic is heard from
 * the speaker with no regular clicks. Proves capture and playback timing
 * before the radio is involved.
 */
#include "config.h"
#include "pins.h"

void app_main(void)
{
    /* TODO:
     *  - adc_continuous on ADC1_CH0 (PIN_MIC) at SAMPLE_RATE_HZ, frames of SAMPLES_PER_BLOCK
     *  - dac_continuous on PIN_DAC at SAMPLE_RATE_HZ
     *  - loop: read block -> remove DC -> scale to 8 bit -> write block
     *  - optional: round-trip through adpcm_encode/adpcm_decode to test the codec
     */
}
