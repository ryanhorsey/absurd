// Absurd Engine — umbrella header.
// Games include this one header. The engine is small enough that the
// compile-time cost of pulling everything in is negligible, and one include
// keeps game code focused on the game.
#pragma once

#include "core/types.h"
#include "core/log.h"
#include "math/math.h"
#include "gfx/color.h"
#include "gfx/framebuffer.h"
#include "gfx/raster.h"
#include "gfx/font.h"
#include "gfx/image.h"
#include "ecs/ecs.h"
#include "platform/input.h"
#include "platform/platform.h"
#include "engine.h"
