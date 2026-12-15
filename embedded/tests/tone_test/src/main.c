/**
 * tone_test - build step 1a. Done when a clean 1 kHz tone plays through the
 * amp and speaker.
 */
#include "config.h"
#include "pins.h"

void app_main(void)
{
    /* TODO:
     *  - dac_continuous on PIN_DAC at SAMPLE_RATE_HZ
     *  - one period of a 1 kHz sine = 16 samples at 16 kHz; fill a buffer
     *  - dac_continuous_write_cyclically() so it plays with no CPU involved
     */
}
