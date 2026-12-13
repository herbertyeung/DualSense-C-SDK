#include "../samples/camp/camp.h"

#include <array>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) { std::cerr << "Failed at line " << __LINE__; return 1; } } while (0)

int main() {
  using namespace camp;
  Command cmd;
  CHECK(!cmd.read("1 1 1 1 45 0"));
  CHECK(!cmd.read("1 1 1 1 45 0 3 256 55 1"));
  CHECK(!cmd.read("1 1 1 1 45 -101 3 0 55 1"));
  CHECK(!cmd.read("1 1 1 1 45 0 3 0 55 1 extra"));
  CHECK(!cmd.read("1 1 0 0 45 0 3 64 55 1 4"));
  CHECK(!cmd.read("1 1 1 0 45 0 3 64 55 1 1"));
  CHECK(cmd.read("1 1 0 0 45 0 3 64 55 1 2"));
  CHECK(cmd.arcade == 2);
  CHECK(cmd.read("1 1 1 1 45 0 3 4 55 1"));
  CHECK(cmd.arcade == 0);
  Frame frame;
  frame.on = true;
  frame.session = 1;
  frame.pressed = DS5_BUTTON_CROSS;
  frame.gesture = DS5_GESTURE_TAP;
  Link link;
  const auto now = Clock::now();
  CHECK(!link.exchange(cmd, now).on);
  CHECK(!link.update(frame, now).active);
  frame.pressed = DS5_BUTTON_L1;
  frame.gesture = 0;
  link.update(frame, now);
  auto result = link.exchange(cmd, now);
  CHECK(result.pressed == (DS5_BUTTON_CROSS | DS5_BUTTON_L1));
  CHECK(result.gesture == DS5_GESTURE_TAP);
  CHECK(link.exchange(cmd, now).pressed == 0);
  CHECK(link.update(frame, now).actions == 4);
  CHECK(link.update(frame, now).actions == 0);
  frame.r = .85f;
  link.update(frame, now);
  frame.r = 0;
  link.update(frame, now);
  CHECK(link.exchange(cmd, now).pull);
  CHECK(!link.exchange(cmd, now).pull);
  CHECK(link.update(frame, now).mic == 1);
  link.exchange(cmd, now);
  Command arcade;
  CHECK(arcade.read("1 1 0 0 45 0 3 64 55 1 3"));
  link.exchange(arcade, now);
  CHECK(link.update(frame, now).actions == 64);
  link.exchange(arcade, now);
  arcade.actions = 0;
  arcade.arcade = 1;
  link.exchange(arcade, now);
  CHECK(link.update(frame, now).actions == 0);
  link.exchange(cmd, now);
  CHECK(!link.update(frame, now + 901ms).mic);
  frame.session = 2;
  link.update(frame, now);
  link.exchange(cmd, now);
  CHECK(!link.update(frame, now).active);
  Breath breath;
  std::array<int16_t, 480> pcm{};
  for (int i = 0; i < 100; ++i) breath.analyze(pcm.data(), pcm.size());
  CHECK(breath.level == 0);
  for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = i % 2 ? 6300 : -6300;
  for (int i = 0; i < 30; ++i) Breath::receive(pcm.data(), sizeof(pcm), nullptr, &breath);
  CHECK(breath.level > 0.95f);
  pcm.fill(0);
  for (int i = 0; i < 100; ++i) breath.analyze(pcm.data(), pcm.size());
  CHECK(breath.level < .01f);
  breath.reset();
  CHECK(breath.level == 0);
  std::cout << "PASS camp command validation, input edges, disconnect, expiry and synthetic microphone levels\n";
}
