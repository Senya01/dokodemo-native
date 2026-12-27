#include "title_effects.h"
#include "core_hash.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {

TitleEffects::TitleEffects(std::filesystem::path directory) : directory_(std::move(directory)) {}

void TitleEffects::SetVolumeSetting(unsigned setting) {
    if (setting >= 5) throw std::out_of_range("Invalid SE setting");
    volume_setting_ = setting;
}

bool TitleEffects::Play(int sequence) {
    if (sequence < 0 || static_cast<std::size_t>(sequence) >= clips_.size()) {
        error_ = "Unsupported menu SE_SYS sequence";
        return false;
    }
    return Play(RoomSound{5, 0, unsigned(sequence), 0, false});
}

bool TitleEffects::PlayOneShot(std::shared_ptr<const audio::PcmClip> clip) {
    for (auto& voice : menu_)
        if (!voice->IsPlaying()) return voice->Play(clip, std::nullopt, error_);
    menu_.push_back(std::make_unique<audio::Win32Player>());
    return menu_.back()->Play(clip, std::nullopt, error_);
}

void TitleEffects::LoadRoomNotes() {
    std::ifstream in(directory_ / "room-effects.bin", std::ios::binary | std::ios::ate);
    const auto size = in.tellg();
    if (size < 8 || size > 16 * 1024 * 1024)
        throw std::runtime_error("Missing or invalid room-effects.bin");
    in.seekg(0);
    in.exceptions(std::ios::failbit | std::ios::badbit);
    std::array<char,4> tag{};
    in.read(tag.data(), tag.size());
    auto word = [&]() {
        std::uint32_t value;
        in.read(reinterpret_cast<char*>(&value), sizeof(value));
        return value;
    };
    const bool has_absent_keys = std::memcmp(tag.data(), "RSE2", 4) == 0;
    const auto count = word();
    // Older packs contained only the requested subset. The complete RSE2
    // has 282 single notes and the two-port outing cue, in SEQD order.
    const bool catalogue = has_absent_keys && count == 283;
    if ((!has_absent_keys && std::memcmp(tag.data(), "RSE1", 4)) || !count || (count > 256 && !catalogue))
        throw std::runtime_error("Invalid room effect bank header");
    auto data_end = size;
    if (has_absent_keys) {
        if (size < 44) throw std::runtime_error("Truncated room effect bank");
        core::Sha256Digest digest;
        data_end -= static_cast<std::streamoff>(digest.size());
        std::vector<std::uint8_t> body(static_cast<size_t>(data_end));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(body.data()), body.size());
        in.read(reinterpret_cast<char*>(digest.data()), digest.size());
        if (core::sha256(body.data(), body.size()) != digest)
            throw std::runtime_error("Room effect bank checksum mismatch");
        in.seekg(8);
    }
    decltype(room_notes_) notes;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::array<unsigned,3> key{word(), word(), word()};
        if (catalogue && !notes.empty() && key <= notes.rbegin()->first)
            throw std::runtime_error("Out-of-order room effect catalogue");
        Note note{word(), word(), {}};
        const auto frames = word();
        if (key[0] > 5 || key[1] > 4 || key[2] > 255 || !note.rate || note.rate > 192000 ||
            note.level > 4096 || !frames || in.tellg() > data_end ||
            std::uint64_t(frames) * 2 > std::uint64_t(data_end - in.tellg()))
            throw std::runtime_error("Invalid room effect note");
        note.samples.resize(frames);
        in.read(reinterpret_cast<char*>(note.samples.data()), frames * 2);
        if (!notes.emplace(key,std::move(note)).second)
            throw std::runtime_error("Duplicate room effect note");
    }
    if (has_absent_keys) {
        const auto count_absent = word();
        if (count_absent > 256 || data_end - in.tellg() != std::streamoff(count_absent) * 12)
            throw std::runtime_error("Invalid absent room effect list");
        for (std::uint32_t i = 0; i < count_absent; ++i) {
            const std::array<unsigned,3> key{word(), word(), word()};
            if (key[0] > 5 || key[1] > 255 || key[2] > 255 || !notes.emplace(key,std::nullopt).second)
                throw std::runtime_error("Invalid absent room effect key");
        }
    }
    if (in.tellg() != data_end) throw std::runtime_error("Extra data after room effect bank");
    room_notes_ = std::move(notes);
}

bool TitleEffects::SetSuspended(bool suspended) {
    bool ok=character_.SetSuspended(suspended, error_);
    for (const auto& voice : menu_)
        if (!voice->SetSuspended(suspended, error_)) ok=false;
    return ok;
}

bool TitleEffects::Play(const RoomSound& request) try {
    error_.clear();
    Voice voice;
    if (!Prepare(request, voice)) return false;
    if (!voice.clip) return true;
    if (voice.character) return character_.Play(std::move(voice.clip), std::nullopt, error_);
    return PlayOneShot(std::move(voice.clip));
} catch (const std::exception& e) {
    error_ = e.what();
    return false;
}

bool TitleEffects::Prepare(const RoomSound& request, Voice& voice) {
    voice = {};
    if (request.group == 4 && request.volume <= (request.scaled ? 255u : 128u)) {
        const std::array<unsigned,3> key{request.bank,request.group,request.sequence};
        if (room_notes_.empty()) LoadRoomNotes();
        if (!room_notes_.count(key)) {
            if (!port_cues_) LoadPortCues();
            // BOOT 587EC/582D8 allocate a fresh port list per sequence.
            // A standalone D1 (593B4 -> 5B040) finds that list empty.
            // It cannot cut another sequence even on the same port number.
            if (port_stops_.count(key)) return true;
        }
    }
    if (request.scaled) {
        if (request.volume > 255) {
            error_ = "Unsupported room sound volume mode";
            return false;
        }
        // 4AD30 first divides the event volume by four, then applies the SE setting.
        const auto gain = std::min(128u, (request.volume / 4) * volume_setting_);
        return MixNote(request, gain, voice);
    }
    // 4ACA0 uses 14834 selector 0 (D85B8) for unscaled requests.
    constexpr unsigned gains[]{0, 15, 45, 70, 105};
    // CComCap 4644C and 46128. Both use a one-shot player, including the
    // finite timeline whose source wave loops between its port commands.
    if (request.bank == 5 && request.group == 1 && (request.sequence == 1 || request.sequence == 3) &&
        request.volume == 128) {
        MixPortCue(request.sequence, gains[volume_setting_], voice);
        return true;
    }
    if (request.bank == 5 && request.group == 1 && request.sequence == 6)
        return MixNote(request, gains[volume_setting_], voice); // CComCard, 41FC0
    // CComCap 466A4 (elimination) and 45AC4 (one seat left) use the local
    // actor bank and t1=0, separate from the character selection voice.
    if (request.bank < 5 && request.group == 4 && (request.sequence == 10 || request.sequence == 5) &&
        request.volume == 128)
        return MixNote(request, gains[volume_setting_], voice);
    // CGuiPresent 43A54 and 44178 both select 4ACA0's unscaled gain.
    if (request.volume == 128 &&
        ((request.bank == 5 && request.group == 1 && request.sequence == 4) ||
         (request.bank < 5 && request.group == 4 && request.sequence == 12)))
        return MixNote(request, gains[volume_setting_], voice);
    if (request.bank != 5 || request.group != 0 || request.sequence >= clips_.size()) {
        error_ = "Unsupported menu SE_SYS sequence";
        return false;
    }
    // Only the menu's sequence 3 owns the character channel.
    voice.character = request.sequence == 3;
    if (volume_setting_ != 3) return MixNote(request, gains[volume_setting_], voice);

    // Packaged WAVs already carry the default gain.
    auto& clip = clips_[request.sequence];
    if (!clip) {
        const auto name = "SE_SYS-" + std::to_string(request.sequence) + ".wav";
        if (!audio::LoadPcm16Wave(directory_ / name, clip, error_)) {
            error_ = name + ": " + error_;
            return false;
        }
    }
    voice.clip = clip;
    return true;
}

void TitleEffects::LoadPortCues() {
    std::ifstream in(directory_ / "room-ports.bin", std::ios::binary | std::ios::ate);
    // RSP2 extends the two RSP1 cues with a count and bounded D1 records.
    constexpr std::size_t cue_bytes = 8 + 2 * 14 * 4 + (3584 + 16660) * 2;
    constexpr std::size_t stop_bytes = 4 + StopRecords{}.size();
    core::Sha256Digest digest;
    const auto size = in.tellg();
    const bool has_stops = size == std::streamoff(cue_bytes + stop_bytes + digest.size());
    if (!in || (!has_stops && size != std::streamoff(cue_bytes + digest.size())))
        throw std::runtime_error("Missing or invalid room-ports.bin");
    in.exceptions(std::ios::failbit | std::ios::badbit);
    in.seekg(0);
    std::vector<std::uint8_t> body(cue_bytes + (has_stops ? stop_bytes : 0));
    in.read(reinterpret_cast<char*>(body.data()),body.size());
    in.read(reinterpret_cast<char*>(digest.data()),digest.size());
    if (core::sha256(body.data(),body.size()) != digest ||
        std::memcmp(body.data(),has_stops ? "RSP2" : "RSP1",4))
        throw std::runtime_error("Invalid port cue bank");
    std::size_t offset = 4;
    const auto word = [&]() {
        if (body.size() - offset < 4) throw std::runtime_error("Truncated port cue header");
        std::uint32_t value;
        std::memcpy(&value,body.data() + offset,4);
        offset += 4;
        return value;
    };
    std::array<PortCue,2> cues{};
    if (word() != cues.size()) throw std::runtime_error("Unexpected port cue count");
    for (unsigned i = 0; i < cues.size(); ++i) {
        auto& cue = cues[i];
        const auto seq = word();
        cue.frames = word();
        cue.loop_begin = word();
        const auto count = word();
        const bool timed = i == 0;
        if (seq != (timed ? 1u : 3u) || !cue.frames || cue.frames > 2 * 44100 ||
            count != (timed ? 3584u : 16660u) || cue.loop_begin != (timed ? 1288u : count))
            throw std::runtime_error("Invalid port cue extent or loop");
        for (auto& port : cue.ports) {
            port = {word(),word(),word(),word(),word()};
            if (!port.rate || port.rate > 192000 || !port.level || port.level > 4096 ||
                port.first >= port.last || port.last > cue.frames ||
                (!timed && (port.first || port.last != (44100ULL * count + port.rate - 1) / port.rate)))
                throw std::runtime_error("Invalid port note");
        }
        const auto& a = cue.ports[0];
        const auto& b = cue.ports[1];
        if (a.number != (timed ? 72u : 63u) || b.number != (timed ? 71u : 51u) ||
            a.first || b.first >= a.last || a.last >= b.last ||
            (timed ? (!b.first || b.last >= cue.frames) : b.last != cue.frames) ||
            count > (body.size() - offset) / 2)
            throw std::runtime_error("Invalid port sequence");
        cue.wave.resize(count);
        std::memcpy(cue.wave.data(),body.data() + offset,count * 2);
        offset += count * 2;
    }
    if (offset != cue_bytes) throw std::runtime_error("Unexpected port cue size");
    PortStops stops;
    if (has_stops) {
        StopRecords records{};
        if (word() != stop_count || records.size() != body.size() - offset)
            throw std::runtime_error("Invalid standalone port stop count");
        std::memcpy(records.data(),body.data() + offset,records.size());
        stops = DecodePortStops(records);
    }
    port_stops_ = std::move(stops);
    port_cues_ = std::move(cues);
}

TitleEffects::PortStops TitleEffects::DecodePortStops(const StopRecords& records) {
    PortStops stops;
    if (room_notes_.empty()) LoadRoomNotes();
    // D0 ports start at 32. The dry catalogue counts the outing pair
    // once and excludes the two two-port CComCap sequences entirely.
    std::array<unsigned,6> notes{}, slots{};
    const auto group_size = [](unsigned bank) { return bank == 5 ? 11u : 26u; };
    for (const auto& [key,note] : room_notes_) {
        if (!note) continue;
        ++notes.at(key[0]);
        if (key[1] != 4) continue;
        if (key[2] >= group_size(key[0]))
            throw std::runtime_error("Invalid group 4 note index");
        ++slots.at(key[0]);
    }
    notes[5] += 1 + 2 * 2;
    for (std::size_t offset = 0; offset < records.size(); offset += 8) {
        const auto* p = records.data() + offset;
        const std::array<unsigned,3> key{p[0],p[1],p[2]};
        const auto bank = key[0];
        const unsigned port = (p[6] >> 4) * 10u + (p[6] & 15u);
        if (bank >= notes.size() || key[1] != 4 || key[2] >= group_size(bank) ||
            p[3] != 4 || p[4] != 0xd1 || p[5] != 1 || (p[6] & 15) > 9 || p[6] > 0x99 ||
            p[7] != 0xff || port != 32 + notes[bank] || room_notes_.count(key) ||
            (!stops.empty() && key <= stops.rbegin()->first))
            throw std::runtime_error("Invalid standalone port stop");
        stops.emplace(key,port);
        ++slots[bank];
    }
    for (unsigned bank = 0; bank < slots.size(); ++bank)
        if (slots[bank] != group_size(bank))
            throw std::runtime_error("Incomplete group 4 sequences");
    return stops;
}

void TitleEffects::MixPortCue(unsigned sequence, unsigned gain, Voice& voice) {
    if (!port_cues_) LoadPortCues();
    const auto& cue = (*port_cues_)[sequence == 1 ? 0 : 1];
    constexpr std::int64_t rate = 44100;
    // Keep interpolation and both ports in a wide accumulator. Each port
    // receives the live SE gain and centre pan before a single PCM rounding.
    std::vector<std::int64_t> mix(cue.frames);
    const auto count = cue.wave.size();
    for (const auto& port : cue.ports) {
        const auto scale = (port.level * gain / 128) * 2896 / 4096;
        for (auto frame = port.first; frame < port.last; ++frame) {
            const auto time = std::int64_t(frame - port.first) * port.rate;
            auto source = static_cast<std::size_t>(time / rate);
            const auto fraction = time % rate;
            if (source >= count) {
                if (cue.loop_begin == count) throw std::runtime_error("Port outlasted the waveform");
                source = cue.loop_begin + (source - cue.loop_begin) % (count - cue.loop_begin);
            }
            const auto next = source + 1 == count ? cue.loop_begin : source + 1;
            const int following = next == count ? 0 : cue.wave[next];
            mix[frame] += ((rate - fraction) * cue.wave[source] + fraction * following) * scale;
        }
    }
    auto clip = std::make_shared<audio::PcmClip>();
    clip->channels = 2;
    clip->sample_rate = rate;
    clip->samples.reserve(cue.frames * 2);
    constexpr auto divisor = rate * 4096;
    for (const auto total : mix) {
        const auto value = total / divisor - (total % divisor < 0);
        const auto sample = static_cast<std::int16_t>(std::clamp<std::int64_t>(value,-32768,32767));
        clip->samples.push_back(sample);
        clip->samples.push_back(sample);
    }
    voice.clip = std::move(clip);
}

bool TitleEffects::MixNote(const RoomSound& request, unsigned gain, Voice& voice) {
    if (room_notes_.empty()) LoadRoomNotes();
    const auto it = room_notes_.find({request.bank, request.group, request.sequence});
    if (it == room_notes_.end()) {
        error_ = "Unknown room sound note";
        return false;
    }
    // 88E8's motion callback discards the sound handle. A source lookup
    // which yields null starts no note; unknown requests still fail above.
    if (!it->second) return true;
    const auto& note = *it->second;
    const int level = static_cast<int>((note.level * gain / 128) * 2896 / 4096);
    auto clip = std::make_shared<audio::PcmClip>();
    clip->channels = 2;
    clip->sample_rate = note.rate;
    clip->samples.reserve(note.samples.size() * 2);
    for (auto raw : note.samples) {
        const auto sample = static_cast<std::int16_t>(raw * level >> 12);
        clip->samples.push_back(sample);
        clip->samples.push_back(sample);
    }
    voice.clip = std::move(clip);
    return true;
}

} // namespace dokodemo::gameplay
