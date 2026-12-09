/* Edition table selector for EmotionalSense-Metro (game/editions/<key>.h).
 * CMake passes -DMETRO_EDITION_HEADER="editions/<key>.h"; default is ce_kr. */
#pragma once

#ifndef METRO_EDITION_HEADER
#define METRO_EDITION_HEADER "editions/ce_kr.h"
#endif
#include METRO_EDITION_HEADER

#define METRO_CAT_(a, b) a##b
#define METRO_CAT(a, b)  METRO_CAT_(a, b)
#define METRO_WRAP(f)    METRO_CAT(__wrap_psp_func_, f)
#define METRO_REAL(f)    METRO_CAT(__real_psp_func_, f)
