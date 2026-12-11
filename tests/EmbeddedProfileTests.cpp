#include "config/EmbeddedProfiles.h"

#include "config/Settings.h"

#include "TestFramework.h"

#include <cctype>
#include <cmath>
#include <cstddef>
#include <string>

using namespace sinefold;

namespace
{

const EmbeddedProfile* findProfile (const std::string& title)
{
    for (const auto& profile : embeddedEqProfiles())
    {
        if (profile.title == title)
            return &profile;
    }

    return nullptr;
}

// The generated list is ordered with this rule, so the test must use it too.
std::string lowered (std::string text)
{
    for (auto& character : text)
        character = static_cast<char> (std::tolower (static_cast<unsigned char> (character)));

    return text;
}

} // namespace

TEST_CASE (embedded_profiles_are_listed_and_sorted)
{
    const auto& profiles = embeddedEqProfiles();

    CHECK (profiles.size() > 1000);

    for (std::size_t i = 0; i < profiles.size(); ++i)
    {
        CHECK (! profiles[i].title.empty());

        if (i > 0)
            CHECK (lowered (profiles[i - 1].title) <= lowered (profiles[i].title));
    }
}

TEST_CASE (embedded_profiles_hold_loadable_settings)
{
    for (const auto& profile : embeddedEqProfiles())
    {
        CHECK (! profile.name.empty());
        CHECK (profile.eq.preampDb >= kEqMinPreampDb);
        CHECK (profile.eq.preampDb <= kEqMaxPreampDb);

        auto nonNeutral = 0;

        for (const auto& band : profile.eq.bands)
        {
            CHECK (band.frequency >= kEqMinFrequency);
            CHECK (band.frequency <= kEqMaxFrequency);
            CHECK (band.gainDb >= kEqMinGainDb);
            CHECK (band.gainDb <= kEqMaxGainDb);
            CHECK (band.q >= kEqMinQ);
            CHECK (band.q <= kEqMaxQ);

            if (! eqBandIsNeutral (band))
                ++nonNeutral;
        }

        CHECK (nonNeutral > 0);
    }
}

TEST_CASE (embedded_profiles_match_the_files_in_profiles_dir)
{
    const auto directory = juce::File (SINEFOLD_PROFILES_DIR);

    if (! directory.isDirectory())
    {
        CHECK (true); // checkout without the profile folder; nothing to compare
        return;
    }

    for (const auto& profile : embeddedEqProfiles())
    {
        const auto file = directory.getChildFile (juce::String (profile.name) + ".json");
        CHECK (file.existsAsFile());

        if (! file.existsAsFile())
            continue;

        EqSettings eq;
        std::string name;
        std::string error;
        CHECK (loadEqProfileFromFile (file, eq, name, error));
        CHECK (error.empty());
        CHECK_EQ (name, profile.name);
        CHECK_NEAR (eq.preampDb, profile.eq.preampDb, 1e-9);

        for (std::size_t i = 0; i < profile.eq.bands.size(); ++i)
        {
            const auto& expected = profile.eq.bands[i];
            const auto& actual = eq.bands[i];

            CHECK (actual.type == expected.type);
            CHECK_NEAR (actual.frequency, expected.frequency, 1e-9);
            CHECK_NEAR (actual.gainDb, expected.gainDb, 1e-9);
            CHECK_NEAR (actual.q, expected.q, 1e-9);
        }
    }
}

TEST_CASE (embedded_profiles_include_a_known_headphone)
{
    const auto* hd600 = findProfile ("Sennheiser HD600");

    CHECK (hd600 != nullptr);

    if (hd600 == nullptr)
        return;

    CHECK_EQ (hd600->name, std::string ("Oratory1990-Sennheiser-HD600"));
    CHECK_NEAR (hd600->eq.preampDb, -9.3, 1e-9);
    CHECK_NEAR (hd600->eq.bands[0].frequency, 20.0, 1e-9);
    CHECK_NEAR (hd600->eq.bands[0].gainDb, 4.0, 1e-9);
    CHECK (hd600->eq.bands[2].type == EqFilterType::lowShelf);
    CHECK (hd600->eq.bands[5].type == EqFilterType::highShelf);
    CHECK (hd600->eq.bands[9].type == EqFilterType::highShelf);
    CHECK_NEAR (hd600->eq.bands[9].gainDb, -4.0, 1e-9);
}

TEST_CASE (eq_profile_text_carries_name_and_title)
{
    const std::string json =
        "{\"format\":\"sinefold-eq\",\"version\":1,\"name\":\"the-slug\","
        "\"title\":\"The Label\",\"eq\":{\"preampDb\":-3.0,\"bands\":["
        "{\"type\":\"peak\",\"frequency\":100,\"gainDb\":2.0,\"q\":1.0}]}}";

    EqSettings eq;
    std::string name;
    std::string error;
    std::string title;

    CHECK (loadEqProfileFromText (json, eq, name, error, &title));
    CHECK (error.empty());
    CHECK_EQ (name, std::string ("the-slug"));
    CHECK_EQ (title, std::string ("The Label"));
    CHECK_NEAR (eq.preampDb, -3.0, 1e-9);

    // A profile without a title leaves it empty, and the pointer is optional.
    const std::string bare = "{\"preampDb\":0.0,\"bands\":[]}";

    CHECK (loadEqProfileFromText (bare, eq, name, error));
    CHECK (name.empty());
    CHECK (loadEqProfileFromText (bare, eq, name, error, &title));
    CHECK (title.empty());
}
