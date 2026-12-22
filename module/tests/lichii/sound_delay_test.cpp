// Tests for the puppet sounds' wait for the pose (lichii/hook/coop_link_sound.h, Heard::Ready; PLAN-saria-face.md).
#include <doctest/doctest.h>

#include "coop_link_sound.h"

TEST_CASE("link sound: a heard sound waits the delay, then plays, and no delay plays at once") {
    CoopLinkSound::Heard heard;
    CHECK(heard.Ready(1000, 80));   // (nothing waits)
    heard.Push("Vo_Attack", 1000);
    CHECK(heard.Ready(1000, 0));
    CHECK_FALSE(heard.Ready(1000, 80));
    CHECK_FALSE(heard.Ready(1079, 80));
    CHECK(heard.Ready(1080, 80));
    const auto s = heard.Pop(1080);
    REQUIRE(s);
    CHECK(s->name == "Vo_Attack");
    CHECK(CoopLinkSound::kMaxDelayMs < CoopLinkSound::kHeardStaleMs);
}
