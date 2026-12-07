#include "../Source/LogicBridge/LogicProtocol.h"
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

namespace
{
void check (bool value, const char* reason) { if (! value) throw std::runtime_error (reason); }
void near (float value, float expected) { check (std::abs (value - expected) < .0001f, "Correct numeric value"); }
void fill (DCCILogic::Model& model, int track, const std::string& name, std::uint64_t time)
{
    const auto p = std::string (DCCILogic::prefix) + "strip/" + std::to_string (track) + "/";
    check (model.receive ({ p + "name", name, 0, true }, time), "Full track name accepted");
    for (const auto& field : { "volume", "pan", "solo", "mute" })
        check (model.receive ({ p + field, {}, std::string (field) == "volume" ? .72f : std::string (field) == "pan" ? .5f : 0, false }, time), "Native value accepted");
    check (model.receive ({ p + "volume/value", "-8.75 dB", 0, true }, time), "Native dB string accepted");
}
}
int main()
{
    try
    {
        for (const float number : { 0.0f, 1.0f, .625f, -1.0f, 16384.0f })
        {
            const auto data = DCCILogic::encode ("/dcci/test", number);
            std::vector<DCCILogic::Message> messages;
            check (DCCILogic::decode (data.data(), data.size(), messages) && messages.size() == 1, "OSC float round trip");
            near (messages.front().number, number);
        }
        const std::string chinese = "\xe4\xb8\xbb\xe5\x94\xb1 / Voix \xc3\xa9";
        const auto text = DCCILogic::encodeText ("/dcci/name", chinese);
        std::vector<DCCILogic::Message> messages;
        check (DCCILogic::decode (text.data(), text.size(), messages) && messages.front().text == chinese, "Unicode OSC string preserved");
        const auto invalid = DCCILogic::encode ("/dcci/test", std::numeric_limits<float>::quiet_NaN());
        check (! DCCILogic::decode (invalid.data(), invalid.size(), messages), "Nonfinite packets rejected");
        std::vector<std::uint8_t> bundle;
        DCCILogic::appendString (bundle, "#bundle"); DCCILogic::append32 (bundle, 0); DCCILogic::append32 (bundle, 1);
        DCCILogic::append32 (bundle, static_cast<std::uint32_t> (text.size())); bundle.insert (bundle.end(), text.begin(), text.end());
        DCCILogic::append32 (bundle, 9999);
        const auto previous = messages.size();
        check (! DCCILogic::decode (bundle.data(), bundle.size(), messages) && messages.size() == previous, "Malformed bundle applies no partial messages");
        for (const auto& sample : { std::pair { "-inf dB", -100.0f }, { "\xe2\x88\x92\x31\x32,3\xe2\x80\xaf\x64\x42", -12.3f }, { "+6.0 dB", 6.0f } })
        { const auto db = DCCILogic::parseDb (sample.first); check (db.has_value(), "Localized native dB parsed"); near (*db, sample.second); }
        for (const auto* sample : { "NaN", "INF", "99 dB", "6 dB trailing", "", ".", "-" })
            check (! DCCILogic::parseDb (sample), "Invalid native dB rejected");

        DCCILogic::Model model; model.reset (1000);
        check (model.receive ({ std::string (DCCILogic::prefix) + "bank", {}, 0, false }, 1000), "Zero-bank feedback accepted");
        fill (model, 1, chinese, 1010);
        check (! model.find (chinese, 1100), "Mapping waits for structural changes to settle");
        check (model.find (chinese, 1210) == 1, "Full Unicode name uniquely matched");
        near (model.at (1).db, -8.75f); near (model.at (1).position, .72f);
        const auto revision = model.revision();
        fill (model, 2, chinese, 1300);
        check (! model.find (chinese, 1600), "Duplicate names never select an arbitrary track");
        check (model.revision() != revision, "Reorder invalidates old binding generation");
        fill (model, 1, "Drums", 1700); fill (model, 2, chinese, 1700);
        check (model.find (chinese, 2000) == 2, "New order is resolved after complete feedback");
        check (model.receive ({ std::string (DCCILogic::prefix) + "bank", {}, 1, false }, 2100), "Bank change observed");
        check (! model.find (chinese, 3000), "Nonzero bank cannot reuse cached positions");
        check (model.receive ({ std::string (DCCILogic::prefix) + "bank", {}, 0, false }, 3100), "Bank returns to zero");
        check (! model.find (chinese, 4000), "Fresh complete feedback required after bank reset");
        for (int i = 1; i <= DCCILogic::stripCount; ++i) fill (model, i, "Track " + std::to_string (i), 4100);
        check (model.find ("Track 256", 4500) == 256, "Every advertised strip can be addressed");
        const auto p = std::string (DCCILogic::prefix) + "strip/256/volume";
        check (! model.receive ({ p, {}, 2, false }, 4600), "Out-of-range fader position rejected");
        check (! model.receive ({ p, {}, std::numeric_limits<float>::infinity(), false }, 4600), "Model also rejects nonfinite values directly");
        std::mt19937 random (42);
        for (int i = 0; i < 50000; ++i)
        {
            std::vector<std::uint8_t> bytes (static_cast<std::size_t> (random() % 512));
            for (auto& byte : bytes) byte = static_cast<std::uint8_t> (random());
            std::vector<DCCILogic::Message> decoded;
            DCCILogic::decode (bytes.data(), bytes.size(), decoded);
        }
        std::cout << "Logic OSC codec, native readout, mapping, duplicate/reorder/bank safeguards and malformed-packet checks passed\n";
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
