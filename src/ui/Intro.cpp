#include "ui/Intro.h"

#include "hal/Feedback.h"

namespace cyd::ui {
__attribute__((weak)) void playIntro(UiContext& ctx) {
  if (ctx.feedback) ctx.feedback->cue(feedback::Cue::PowerOn);
}
}  // namespace cyd::ui
