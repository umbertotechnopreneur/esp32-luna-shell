#include "CODY_pixel_demo.hpp"

#include <bitset>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <tuple>

namespace {

using namespace CODY;

// condition: Required behavior of the portable Muse owner.
// message: Describes the condition if the contract fails.
void require(bool condition, const char *message)
{
    if (condition) return;
    std::fprintf(stderr, "Muse expression: %s\n", message);
    std::exit(EXIT_FAILURE);
}

// view: The production display-owned Muse view used by this fixture.
// at_us: Monotonic active time of a composed frame.
void prepare(PixelDemoView &view, int64_t at_us)
{
    SceneContent content{};
    require(prepare_pixel_demo(view, at_us, content) == ESP_OK, "frame composition failed");
}

// No parameters. Walk one full showcase bag through the production compositor and owner.
void check_showcase()
{
    MuseShowcase reference;
    PixelDemoView view({0, 0, 192, 192});
    prepare(view, 0);
    retire_pixel_demo(view);
    std::set<std::tuple<PixelAvatarPose, bool, MuseSymbol, MuseEmotion>> entries;
    std::bitset<static_cast<size_t>(MuseSymbol::Count)> symbols;
    for (int64_t slot = 1; slot <= 15; ++slot) {
        const int64_t at_ms = slot * kMuseShowcaseIntervalMs;
        const auto expected = reference.sample(at_ms);
        require(entries.emplace(expected.pose, expected.working, expected.symbol, expected.emotion).second,
            "a showcase entry repeated before the bag completed");
        if (expected.emotion == MuseEmotion::None) symbols.set(static_cast<size_t>(expected.symbol));
        prepare(view, at_ms * 1000);
        retire_pixel_demo(view);
        require(view.retired_symbol == expected.symbol && view.retired_emotion == expected.emotion,
            "the owner failed to publish the displayed showcase expression");
        const uint32_t presentation = view.retired_emotion_sequence;
        require((presentation != 0) == (expected.emotion != MuseEmotion::None),
            "the expression sequence did not represent the retired emotion");
        prepare(view, at_ms * 1000 + 40000);
        retire_pixel_demo(view);
        require(view.retired_emotion_sequence == presentation, "a redraw published a second expression");
    }
    require(symbols.all(), "the showcase lost a standalone manga symbol");
    require(entries.contains({PixelAvatarPose::Idle, false, MuseSymbol::Tension, MuseEmotion::Sadness}),
        "sadness and its accompanying icon did not appear");
    require(entries.contains({PixelAvatarPose::Idle, false, MuseSymbol::Sweat, MuseEmotion::Crying}),
        "crying and its accompanying icon did not appear");
}

// No parameters. Exercise the two interactive expressions, their redraws and retirement.
void check_reactions()
{
    PixelDemoView view({0, 0, 192, 192});
    prepare(view, 0);
    retire_pixel_demo(view);
    prepare(view, 2000000);
    retire_pixel_demo(view);

    start_pixel_demo_reaction(view);
    prepare(view, 2010000);
    require(view.retired_emotion_sequence == 0, "prepared joy escaped before the frame retired");
    retire_pixel_demo(view);
    const uint32_t joy = view.retired_emotion_sequence;
    require(joy != 0 && view.retired_emotion == MuseEmotion::Joy && view.retired_symbol == MuseSymbol::Heart,
        "an accepted tap did not retire joy and its icon together");
    prepare(view, 2050000);
    retire_pixel_demo(view);
    require(view.retired_emotion_sequence == joy, "a visible tap reaction replayed during redraw");

    start_pixel_demo_reaction(view);
    prepare(view, 2090000);
    retire_pixel_demo(view);
    require(view.retired_emotion == MuseEmotion::Joy && view.retired_emotion_sequence != joy,
        "a second accepted tap reused the first tap's presentation");
    prepare(view, 5100000);
    retire_pixel_demo(view);
    require(view.retired_emotion_sequence == 0, "expired joy left an active presentation");

    observe_pixel_demo_motion(view, {0, 0, 5110000, 0, true}, 5110000);
    observe_pixel_demo_motion(view, {12, 0, 5140000, 0, true}, 5140000);
    prepare(view, 5150000);
    require(view.retired_emotion_sequence == 0, "prepared fear escaped before the frame retired");
    retire_pixel_demo(view);
    const uint32_t fear = view.retired_emotion_sequence;
    require(fear != 0 && view.retired_emotion == MuseEmotion::Fear && view.retired_symbol == MuseSymbol::Exclamation,
        "fresh motion did not retire fear and its icon together");
    prepare(view, 5190000);
    retire_pixel_demo(view);
    require(view.retired_emotion_sequence == fear, "continuous motion invented a second expression on redraw");

    hide_pixel_demo(view);
    require(view.retired_emotion == MuseEmotion::None && view.retired_emotion_sequence == 0,
        "a hidden mascot retained audible emotion");
    view.manual = true;
    view.manual_symbol = MuseSymbol::Heart;
    prepare(view, 5300000);
    retire_pixel_demo(view);
    prepare(view, 5340000);
    retire_pixel_demo(view);
    require(view.retired_symbol == MuseSymbol::Heart && view.retired_emotion_sequence == 0,
        "a copied manual preview converted a symbol into an organic expression");
}

// No parameters. Render the authored face at the same pose and time without any manga icon.
void check_authored_pixels()
{
    constexpr uint32_t seed = 31;
    PixelAvatarFrame neutral{}, sad{}, crying{};
    PixelAvatarInput input{PixelAvatarPose::Idle, 2400, 400, kPixelAvatarReactionMs};
    reset_muse_animation(seed);
    require(compose_muse_frame(neutral, input) == PixelAvatarComposeStatus::Ok, "neutral renderer failed");
    input.style.emotion = MuseEmotion::Sadness;
    reset_muse_animation(seed);
    require(compose_muse_frame(sad, input) == PixelAvatarComposeStatus::Ok, "sad expression renderer failed");
    input.style.emotion = MuseEmotion::Crying;
    reset_muse_animation(seed);
    require(compose_muse_frame(crying, input) == PixelAvatarComposeStatus::Ok, "crying expression renderer failed");
    require(neutral.cells != sad.cells && neutral.cells != crying.cells && sad.cells != crying.cells,
        "sadness, crying and neutral faces rendered the same artwork");
}

} // namespace

// No parameters. Returns only after the focused Muse contracts pass.
int main()
{
    check_showcase();
    check_reactions();
    check_authored_pixels();
    std::puts("Muse expression contracts passed.");
    return EXIT_SUCCESS;
}
