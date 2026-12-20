/*
  File: output_report.h
  Author: Herbert Yeung
  Purpose: Internal DualSense USB output report state and builder declarations.
*/

#ifndef DS5_OUTPUT_REPORT_H
#define DS5_OUTPUT_REPORT_H

#include <stdint.h>

#include <dualsense/dualsense.h>

using ds5_output_state = ds5_feedback;

typedef struct ds5_internal_output_report {
  uint8_t bytes[78];
  uint32_t size;
} ds5_internal_output_report;

enum class ds5_output_update { all, non_trigger, left_trigger, right_trigger, rumble };

ds5_internal_output_report ds5_internal_build_speaker_report();
ds5_internal_output_report ds5_internal_build_headphones_report();
ds5_internal_output_report ds5_internal_build_usb_output_report(
    const ds5_output_state* state, ds5_output_update update = ds5_output_update::all,
    const uint8_t* curve = nullptr, bool waveform_active = false);

#endif
