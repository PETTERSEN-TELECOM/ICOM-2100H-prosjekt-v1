// civ.h - CI-V helper functions for IC-2100H
#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace CIV {
    bool openCOMPort(const std::wstring& comName);
    void closeCOMPort();
    bool writeRadio(const std::vector<uint8_t>& data);
    bool readRadioUntilEnd(std::vector<uint8_t>& out, int timeoutMs = 500);

    // VFO helpers
    bool readVFO(unsigned long &outFrequencyHz); // reads VFO and writes frequency
    bool writeVFO(unsigned long frequencyHz);    // sets VFO frequency

    // Memory (model-specific): stubs provided; may need adjustments per manual
    bool readMemoryChannel(int memIndex, unsigned long &outFrequencyHz, std::wstring &outName);
    bool writeMemoryChannel(int memIndex, unsigned long frequencyHz, const std::wstring &name);
}
