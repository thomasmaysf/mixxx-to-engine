#include "protobuf_lite.hpp"

#include <cstring>

namespace mte {
namespace {

class Reader {
public:
    explicit Reader(const std::vector<uint8_t>& data) : data_(data) {}

    bool eof() const { return pos_ >= data_.size(); }

    bool read_varint(uint64_t& value) {
        value = 0;
        int shift = 0;
        while (pos_ < data_.size() && shift <= 63) {
            const uint8_t byte = data_[pos_++];
            value |= static_cast<uint64_t>(byte & 0x7F) << shift;
            if ((byte & 0x80) == 0) {
                return true;
            }
            shift += 7;
        }
        return false;
    }

    bool read_fixed64(uint64_t& value) {
        if (pos_ + 8 > data_.size()) {
            return false;
        }
        std::memcpy(&value, data_.data() + pos_, 8);
        pos_ += 8;
        return true;
    }

    bool read_bytes(std::vector<uint8_t>& out) {
        uint64_t len = 0;
        if (!read_varint(len) || pos_ + len > data_.size()) {
            return false;
        }
        out.assign(data_.begin() + static_cast<std::ptrdiff_t>(pos_),
                   data_.begin() + static_cast<std::ptrdiff_t>(pos_ + len));
        pos_ += static_cast<size_t>(len);
        return true;
    }

    bool skip(uint32_t wire) {
        uint64_t tmp = 0;
        std::vector<uint8_t> bytes;
        switch (wire) {
        case 0:
            return read_varint(tmp);
        case 1:
            return read_fixed64(tmp);
        case 2:
            return read_bytes(bytes);
        case 5:
            if (pos_ + 4 > data_.size()) {
                return false;
            }
            pos_ += 4;
            return true;
        default:
            return false;
        }
    }

    const std::vector<uint8_t>& data() const { return data_; }
    size_t pos() const { return pos_; }

private:
    const std::vector<uint8_t>& data_;
    size_t pos_ = 0;
};

int32_t as_int32(uint64_t value) {
    return static_cast<int32_t>(static_cast<uint32_t>(value));
}

double as_double(uint64_t bits) {
    double value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool decode_bpm(const std::vector<uint8_t>& data, std::optional<double>& bpm) {
    Reader reader(data);
    while (!reader.eof()) {
        uint64_t tag = 0;
        if (!reader.read_varint(tag)) {
            return false;
        }
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 7);
        if (field == 1 && wire == 1) {
            uint64_t bits = 0;
            if (!reader.read_fixed64(bits)) {
                return false;
            }
            bpm = as_double(bits);
        } else if (!reader.skip(wire)) {
            return false;
        }
    }
    return true;
}

bool decode_beat(const std::vector<uint8_t>& data, std::optional<int32_t>& frame) {
    Reader reader(data);
    while (!reader.eof()) {
        uint64_t tag = 0;
        if (!reader.read_varint(tag)) {
            return false;
        }
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 7);
        if (field == 1 && wire == 0) {
            uint64_t value = 0;
            if (!reader.read_varint(value)) {
                return false;
            }
            frame = as_int32(value);
        } else if (!reader.skip(wire)) {
            return false;
        }
    }
    return true;
}

bool decode_signal(const std::vector<uint8_t>& data, std::vector<int32_t>& values) {
    Reader reader(data);
    while (!reader.eof()) {
        uint64_t tag = 0;
        if (!reader.read_varint(tag)) {
            return false;
        }
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 7);
        if (field == 1 && wire == 0) {
            uint64_t value = 0;
            if (!reader.read_varint(value)) {
                return false;
            }
            values.push_back(as_int32(value));
        } else if (field == 1 && wire == 2) {
            std::vector<uint8_t> packed;
            if (!reader.read_bytes(packed)) {
                return false;
            }
            Reader packed_reader(packed);
            while (!packed_reader.eof()) {
                uint64_t value = 0;
                if (!packed_reader.read_varint(value)) {
                    return false;
                }
                values.push_back(as_int32(value));
            }
        } else if (!reader.skip(wire)) {
            return false;
        }
    }
    return true;
}

bool decode_filtered(const std::vector<uint8_t>& data, ProtoWaveform& out) {
    Reader reader(data);
    while (!reader.eof()) {
        uint64_t tag = 0;
        if (!reader.read_varint(tag)) {
            return false;
        }
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 7);
        if (wire == 2 && (field == 1 || field == 2 || field == 3)) {
            std::vector<uint8_t> nested;
            if (!reader.read_bytes(nested)) {
                return false;
            }
            std::vector<int32_t>* dest = field == 1 ? &out.low : field == 2 ? &out.mid : &out.high;
            dest->clear();
            if (!decode_signal(nested, *dest)) {
                return false;
            }
        } else if (!reader.skip(wire)) {
            return false;
        }
    }
    return true;
}

void write_varint(std::vector<uint8_t>& out, uint64_t value) {
    while (value >= 0x80) {
        out.push_back(static_cast<uint8_t>(value | 0x80));
        value >>= 7;
    }
    out.push_back(static_cast<uint8_t>(value));
}

void write_tag(std::vector<uint8_t>& out, uint32_t field, uint32_t wire) {
    write_varint(out, (static_cast<uint64_t>(field) << 3) | wire);
}

void write_bytes_field(std::vector<uint8_t>& out, uint32_t field, const std::vector<uint8_t>& bytes) {
    write_tag(out, field, 2);
    write_varint(out, bytes.size());
    out.insert(out.end(), bytes.begin(), bytes.end());
}

std::vector<uint8_t> encode_signal(const std::vector<int32_t>& values) {
    std::vector<uint8_t> packed;
    for (int32_t value : values) {
        write_varint(packed, static_cast<uint32_t>(value));
    }
    std::vector<uint8_t> signal;
    write_bytes_field(signal, 1, packed);
    write_tag(signal, 2, 0);
    write_varint(signal, 2);
    write_tag(signal, 3, 0);
    write_varint(signal, 0);
    return signal;
}

}  // namespace

bool decode_beatgrid(const std::vector<uint8_t>& data, ProtoBeatGrid& out) {
    out = {};
    Reader reader(data);
    while (!reader.eof()) {
        uint64_t tag = 0;
        if (!reader.read_varint(tag)) {
            return false;
        }
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 7);
        if (wire == 2 && (field == 1 || field == 2)) {
            std::vector<uint8_t> nested;
            if (!reader.read_bytes(nested)) {
                return false;
            }
            if (field == 1) {
                if (!decode_bpm(nested, out.bpm)) {
                    return false;
                }
            } else if (!decode_beat(nested, out.first_beat_frame)) {
                return false;
            }
        } else if (!reader.skip(wire)) {
            return false;
        }
    }
    return out.bpm.has_value() && out.first_beat_frame.has_value();
}

bool decode_beatmap(const std::vector<uint8_t>& data, ProtoBeatMap& out) {
    out = {};
    Reader reader(data);
    while (!reader.eof()) {
        uint64_t tag = 0;
        if (!reader.read_varint(tag)) {
            return false;
        }
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 7);
        if (field == 1 && wire == 2) {
            std::vector<uint8_t> nested;
            if (!reader.read_bytes(nested)) {
                return false;
            }
            std::optional<int32_t> frame;
            if (!decode_beat(nested, frame)) {
                return false;
            }
            if (frame.has_value()) {
                out.frames.push_back(*frame);
            }
        } else if (!reader.skip(wire)) {
            return false;
        }
    }
    return out.frames.size() >= 2;
}

bool decode_waveform(const std::vector<uint8_t>& data, ProtoWaveform& out) {
    out = {};
    Reader reader(data);
    bool have_filtered = false;
    while (!reader.eof()) {
        uint64_t tag = 0;
        if (!reader.read_varint(tag)) {
            return false;
        }
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 7);
        if (field == 3 && wire == 2) {
            std::vector<uint8_t> nested;
            if (!reader.read_bytes(nested) || !decode_signal(nested, out.all)) {
                return false;
            }
        } else if (field == 4 && wire == 2) {
            std::vector<uint8_t> nested;
            if (!reader.read_bytes(nested) || !decode_filtered(nested, out)) {
                return false;
            }
            have_filtered = true;
        } else if (!reader.skip(wire)) {
            return false;
        }
    }
    return have_filtered && !out.low.empty() && out.low.size() == out.mid.size() &&
           out.mid.size() == out.high.size();
}

std::vector<uint8_t> encode_beatgrid(double bpm, int32_t first_beat_frame) {
    std::vector<uint8_t> bpm_msg;
    write_tag(bpm_msg, 1, 1);
    uint64_t bits = 0;
    std::memcpy(&bits, &bpm, sizeof(bits));
    for (int i = 0; i < 8; ++i) {
        bpm_msg.push_back(static_cast<uint8_t>((bits >> (8 * i)) & 0xFF));
    }

    std::vector<uint8_t> beat_msg;
    write_tag(beat_msg, 1, 0);
    write_varint(beat_msg, static_cast<uint32_t>(first_beat_frame));

    std::vector<uint8_t> grid;
    write_bytes_field(grid, 1, bpm_msg);
    write_bytes_field(grid, 2, beat_msg);
    return grid;
}

std::vector<uint8_t> encode_beatmap(const std::vector<int32_t>& frames) {
    std::vector<uint8_t> map;
    for (int32_t frame : frames) {
        std::vector<uint8_t> beat;
        write_tag(beat, 1, 0);
        write_varint(beat, static_cast<uint32_t>(frame));
        write_bytes_field(map, 1, beat);
    }
    return map;
}

std::vector<uint8_t> encode_waveform(const std::vector<int32_t>& low,
                                     const std::vector<int32_t>& mid,
                                     const std::vector<int32_t>& high) {
    std::vector<int32_t> all(low.size());
    for (size_t i = 0; i < low.size(); ++i) {
        all[i] = low[i] + mid[i] + high[i];
    }
    std::vector<uint8_t> filtered;
    write_bytes_field(filtered, 1, encode_signal(low));
    write_bytes_field(filtered, 2, encode_signal(mid));
    write_bytes_field(filtered, 3, encode_signal(high));

    std::vector<uint8_t> waveform;
    // visual_sample_rate = 441
    write_tag(waveform, 1, 1);
    double vsr = 441.0;
    uint64_t bits = 0;
    std::memcpy(&bits, &vsr, sizeof(bits));
    for (int i = 0; i < 8; ++i) {
        waveform.push_back(static_cast<uint8_t>((bits >> (8 * i)) & 0xFF));
    }
    // audio_visual_ratio = 100
    write_tag(waveform, 2, 1);
    double avr = 100.0;
    std::memcpy(&bits, &avr, sizeof(bits));
    for (int i = 0; i < 8; ++i) {
        waveform.push_back(static_cast<uint8_t>((bits >> (8 * i)) & 0xFF));
    }
    write_bytes_field(waveform, 3, encode_signal(all));
    write_bytes_field(waveform, 4, filtered);
    return waveform;
}

}  // namespace mte
