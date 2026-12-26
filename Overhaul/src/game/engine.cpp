#include "game/engine.h"

#include "core/diagnostics.h"
#include "core/discord.h"
#include "core/probe.h"
#include "game/antialias.h"
#include "game/camera.h"
#include "game/display.h"
#include "game/distance.h"
#include "game/effects.h"
#include "game/startup.h"
#include "game/frame_rate.h"
#include "game/live.h"
#include "game/minimap.h"
#include "game/shadows.h"
#include "game/timing.h"
#include "gfx/hd_textures.h"
#include "gfx/post_aa.h"

namespace dw5::engine {

void AtLoad() { display::AtLoad(); }

void Install() {
  diagnostics::Install();
  live::Install();
  display::Install();
  antialias::Install();
  shadows::Install();
  distance::Install();
  effects::Install();
  startup::Install();
  minimap::Install();
  camera::Install();
  timing::Install();
  frame_rate::Install();
  post_aa::Install();
  hd::Install();
  probe::Install();
  discord::Install();
}

}  // namespace dw5::engine
