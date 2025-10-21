// civ.cpp (2025) - CI-V full command table + helpers for IC-2100H
// © DATATEKNIKK STUDIOS WEBDESIGNGROUP / PETTERSEN TELECOM SUPPORTSERVICE
//
// NOTES:
// - CI-V framing: FE FE <controller> <radio> <cmd> [data...] FD
// - Controller (PC) typical addr: 0xE0
// - Radio typical addr (IC-2100H): 0x60 (verify in radio settings)
// - Frequency format: 5-byte BCD (10 digits LSB-first nibbles) for many CI-V commands
// - Command verification: entries marked VERIFIED are common across many Icom models.
//   Entries marked UNVERIFIED are model-dependent and must be validated against IC-2100H.
//
// Sources / references:
// - Icom CI-V Reference Manual (CI-V framing, BCD freq formats, command explanations). :contentReference[oaicite:1]{index=1}
// - Icom IC-2100H User/Service manuals for model notes. :contentReference[oaicite:2]{index=2}

#include "civ.h"
#include <windows.h>
#include <vector>
#include <cstdint>
#include <chrono>
#include <thread>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <map>

static HANDLE g_hCom = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_cs;
struct _INIT_CS { _INIT_CS(){ InitializeCriticalSection(&g_cs);} ~_INIT_CS(){ DeleteCriticalSection(&g_cs);} } _init_cs;

// ---------- Command table (code, name, verification flag, note) ----------
struct CivCommandInfo { uint8_t code; const char* name; bool verified; const char* note; };

static const CivCommandInfo g_command_table[] = {
    // VERIFIED (common CI-V)
    { 0x00, "NOP/Reserved", true, "No-op / reserved" },
    { 0x01, "ACK/Status (varies)", false, "Model-dependent" },
    { 0x03, "Read VFO frequency", true, "Returns 5-byte BCD freq (10 digits LSB-first)" },
    { 0x04, "Read operating mode", true, "Mode bytes (model-dependent encoding)" },
    { 0x05, "Set VFO frequency", true, "Send 5-byte BCD frequency" },
    { 0x06, "Set operating mode", true, "Send mode bytes (model-dependent encoding)" },
    { 0x07, "Move to VFO / VFO control", true, "Commonly used for VFO switching" },
    { 0x11, "Read version/ID", true, "Often returns ASCII or structured ID (model-specific)" },

    // Memory (commonly used codes; UNVERIFIED format specifics)
    { 0x17, "Read memory channel", false, "Memory read: payload/response format model-dependent" },
    { 0x18, "Write memory channel", false, "Memory write: payload format model-dependent" },

    // Some frequently seen additional commands (some model-dependent)
    { 0x1A, "Read some status (example)", false, "Model-dependent; often used for UI state" },
    { 0x1B, "Read squelch / SQL", false, "UNVERIFIED: some models use 0x1B/0x1C for SQL" },
    { 0x1C, "Set squelch / SQL", false, "UNVERIFIED" },
    { 0x20, "Read RF power / output", false, "UNVERIFIED" },
    { 0x21, "Set RF power", false, "UNVERIFIED" },
    { 0x2A, "ATT control (attenuator)", false, "UNVERIFIED" },
    { 0x30, "Read tone / CTCSS", false, "UNVERIFIED (many models differ)" },
    { 0x31, "Set tone / CTCSS", false, "UNVERIFIED" },

    // Scan / control group (placeholders - model-specific)
    { 0x40, "Set split on/off", false, "UNVERIFIED" },
    { 0x41, "Read split status", false, "UNVERIFIED" },
    { 0x50, "Start scan", false, "Model-dependent" },
    { 0x51, "Stop scan", false, "Model-dependent" },

    // Generic / legacy / vendor-specific: many models define additional commands in service manuals
    // We'll include them as UNVERIFIED placeholders to make them callable from API.
    { 0x60, "Generic / model-specific 0x60", false, "Placeholder" },
    { 0x61, "Generic / model-specific 0x61", false, "Placeholder" },

    // End marker
    { 0xFF, "END", false, "Table terminator" }
};

// Convenience map for lookup by code
static std::map<uint8_t, const CivCommandInfo*> g_command_map;
static void init_command_map() {
    if (!g_command_map.empty()) return;
    for (const auto &ci : g_command_table) {
        if (ci.code == 0xFF) break;
        g_command_map[(uint8_t)ci.code] = &ci;
    }
}

// ---------- Low-level port helpers ----------
namespace {
    void logHex(const std::string &lbl, const std::vector<uint8_t>& bytes) {
        std::ofstream ofs("civ_commands_debug.log", std::ios::app);
        if (!ofs) return;
        auto now = std::chrono::system_clock::now();
        std::time_t t = std::chrono::system_clock::to_time_t(now);
        ofs << std::put_time(std::localtime(&t), "%F %T") << " " << lbl << " ";
        for (auto b : bytes) ofs << std::hex << std::setw(2) << std::setfill('0') << (int)b << " ";
        ofs << std::dec << "\n";
    }

    bool writePort(const std::vector<uint8_t>& data) {
        EnterCriticalSection(&g_cs);
        if (g_hCom == INVALID_HANDLE_VALUE) { LeaveCriticalSection(&g_cs); return false; }
        DWORD written = 0;
        BOOL ok = WriteFile(g_hCom, data.data(), (DWORD)data.size(), &written, NULL);
        LeaveCriticalSection(&g_cs);
        if (ok && written == data.size()) { logHex("TX", data); return true; }
        logHex("TX_FAIL", data);
        return false;
    }

    bool readUntilFD(std::vector<uint8_t>& out, int timeoutMs) {
        EnterCriticalSection(&g_cs);
        out.clear();
        if (g_hCom == INVALID_HANDLE_VALUE) { LeaveCriticalSection(&g_cs); return false; }
        auto start = std::chrono::steady_clock::now();
        while (true) {
            COMSTAT cs; DWORD errs;
            if (!ClearCommError(g_hCom, &errs, &cs)) break;
            if (cs.cbInQue > 0) {
                std::vector<uint8_t> tmp((size_t)cs.cbInQue);
                DWORD r = 0;
                if (ReadFile(g_hCom, tmp.data(), (DWORD)tmp.size(), &r, NULL) && r > 0) {
                    out.insert(out.end(), tmp.begin(), tmp.begin() + r);
                    if (std::find(out.begin(), out.end(), 0xFD) != out.end()) {
                        logHex("RX", out);
                        LeaveCriticalSection(&g_cs);
                        return true;
                    }
                }
            }
            if (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count() > timeoutMs) break;
            LeaveCriticalSection(&g_cs);
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            EnterCriticalSection(&g_cs);
        }
        if (!out.empty()) logHex("RX_PARTIAL", out);
        LeaveCriticalSection(&g_cs);
        return !out.empty();
    }

    int findStart(const std::vector<uint8_t>& buf) {
        for (size_t i=0;i+1<buf.size();++i) if (buf[i]==0xFE && buf[i+1]==0xFE) return (int)i;
        return -1;
    }

    bool parseFrame(const std::vector<uint8_t>& buf, uint8_t &fromAddr, uint8_t &toAddr, uint8_t &cmd, std::vector<uint8_t>& data) {
        int s = findStart(buf);
        if (s < 0) return false;
        size_t i = (size_t)s;
        if (i + 5 >= buf.size()) return false;
        fromAddr = buf[i+2];
        toAddr   = buf[i+3];
        cmd      = buf[i+4];
        data.clear();
        size_t k = i+5;
        while (k < buf.size() && buf[k] != 0xFD) { data.push_back(buf[k]); ++k; }
        if (k >= buf.size()) return false;
        return true;
    }

    std::vector<uint8_t> buildFrame(uint8_t cmd, const std::vector<uint8_t>& payload = {}) {
        std::vector<uint8_t> v;
        v.push_back(0xFE); v.push_back(0xFE);
        v.push_back(0xE0); // controller PC
        v.push_back(0x60); // radio (IC-2100H typical). If your radio uses a different address, change accordingly.
        v.push_back(cmd);
        v.insert(v.end(), payload.begin(), payload.end());
        v.push_back(0xFD);
        return v;
    }

    // BCD5 helpers (5 bytes, 10 decimal digits, LSB-first)
    std::vector<uint8_t> freqToBCD5(uint64_t hz) {
        int d[10] = {0};
        uint64_t v = hz;
        for (int i=0;i<10;i++){ d[i] = (int)(v % 10); v /= 10; }
        std::vector<uint8_t> out(5);
        for (int i=0;i<5;i++) out[i] = (uint8_t)((d[2*i] & 0x0F) | ((d[2*i+1] & 0x0F) << 4));
        return out;
    }
    uint64_t bcd5ToFreq(const std::vector<uint8_t>& b) {
        if (b.size() < 5) return 0;
        int d[10];
        for (int i=0;i<5;i++){ d[2*i] = b[i] & 0x0F; d[2*i+1] = (b[i] >> 4) & 0x0F; }
        uint64_t r=0, p=1;
        for (int i=0;i<10;i++){ r += (uint64_t)d[i]*p; p*=10; }
        return r;
    }

} // anonymous namespace

// ---------- Public API (CIV namespace) ----------
namespace CIV {

    bool openCOMPort(const std::wstring& comName) {
        EnterCriticalSection(&g_cs);
        if (g_hCom != INVALID_HANDLE_VALUE) { LeaveCriticalSection(&g_cs); return true; }
        std::wstring full = comName;
        if (comName.size() > 4 && comName.substr(0,4) != L"\\\\.\\") full = L"\\\\.\\" + comName;
        g_hCom = CreateFileW(full.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (g_hCom == INVALID_HANDLE_VALUE) { LeaveCriticalSection(&g_cs); return false; }
        DCB dcb = {0}; dcb.DCBlength = sizeof(DCB);
        if (!GetCommState(g_hCom, &dcb)) { CloseHandle(g_hCom); g_hCom = INVALID_HANDLE_VALUE; LeaveCriticalSection(&g_cs); return false; }
        dcb.BaudRate = CBR_9600; dcb.ByteSize = 8; dcb.Parity = NOPARITY; dcb.StopBits = ONESTOPBIT;
        if (!SetCommState(g_hCom, &dcb)) { CloseHandle(g_hCom); g_hCom = INVALID_HANDLE_VALUE; LeaveCriticalSection(&g_cs); return false; }
        COMMTIMEOUTS to = {0};
        to.ReadIntervalTimeout = 50;
        to.ReadTotalTimeoutConstant = 200;
        to.ReadTotalTimeoutMultiplier = 10;
        to.WriteTotalTimeoutConstant = 200;
        to.WriteTotalTimeoutMultiplier = 10;
        SetCommTimeouts(g_hCom, &to);
        PurgeComm(g_hCom, PURGE_RXCLEAR | PURGE_TXCLEAR);
        LeaveCriticalSection(&g_cs);
        init_command_map();
        logHex("PORT_OPEN", std::vector<uint8_t>{});
        return true;
    }

    void closeCOMPort() {
        EnterCriticalSection(&g_cs);
        if (g_hCom != INVALID_HANDLE_VALUE) { CloseHandle(g_hCom); g_hCom = INVALID_HANDLE_VALUE; logHex("PORT_CLOSE", std::vector<uint8_t>{}); }
        LeaveCriticalSection(&g_cs);
    }

    bool sendRawFrame(const std::vector<uint8_t>& frame) {
        return writePort(frame);
    }

    bool sendAndReceive(uint8_t cmd, const std::vector<uint8_t>& payload, std::vector<uint8_t>& response, int timeoutMs = 700) {
        auto frame = buildFrame(cmd, payload);
        if (!writePort(frame)) return false;
        std::vector<uint8_t> raw;
        if (!readUntilFD(raw, timeoutMs)) return false;
        uint8_t from,to,rcmd; std::vector<uint8_t> data;
        if (!parseFrame(raw, from, to, rcmd, data)) return false;
        response = data;
        return true;
    }

    // VERIFIED: Read VFO (returns Hz)
    bool readVFO(unsigned long &outHz) {
        std::vector<uint8_t> data;
        if (!sendAndReceive(0x03, {}, data, 700)) return false;
        if (data.size() < 5) return false;
        std::vector<uint8_t> b5(data.begin(), data.begin()+5);
        uint64_t hz = bcd5ToFreq(b5);
        outHz = (unsigned long)hz;
        return true;
    }

    // VERIFIED: Write VFO (set Hz)
    bool writeVFO(unsigned long hz) {
        auto b5 = freqToBCD5(hz);
        auto frame = buildFrame(0x05, b5);
        return writePort(frame);
    }

    // Read/Write mode (VERIFIED as generic; interpretation model-specific)
    bool readMode(std::vector<uint8_t>& outMode) {
        return sendAndReceive(0x04, {}, outMode, 400);
    }
    bool writeMode(const std::vector<uint8_t>& modePayload) {
        auto frame = buildFrame(0x06, modePayload);
        return writePort(frame);
    }

    // Memory read/write (UNVERIFIED - model dependent)
    bool readMemoryChannel(int index, unsigned long &outHz, std::wstring &outName) {
        std::vector<uint8_t> resp;
        if (!sendAndReceive(0x17, std::vector<uint8_t>{(uint8_t)index}, resp, 900)) return false;
        // Heuristic: find 5 bytes in resp that look like BCD5
        for (size_t i=0;i+4<resp.size();++i) {
            bool ok = true;
            for (int j=0;j<5;j++){
                uint8_t hi = (resp[i+j]>>4)&0x0F, lo = resp[i+j]&0x0F;
                if (hi>9 || lo>9) { ok=false; break; }
            }
            if (ok) {
                std::vector<uint8_t> b5(resp.begin()+i, resp.begin()+i+5);
                outHz = (unsigned long)bcd5ToFreq(b5);
                std::wostringstream ws; ws << L"MEM-" << index; outName = ws.str();
                return true;
            }
        }
        return false;
    }

    bool writeMemoryChannel(int index, unsigned long hz, const std::wstring &name) {
        auto b5 = freqToBCD5(hz);
        std::vector<uint8_t> payload; payload.push_back((uint8_t)index);
        payload.insert(payload.end(), b5.begin(), b5.end());
        // NOTE: name/mode fields omitted (model-dependent)
        return writePort(buildFrame(0x18, payload));
    }

    // Read version / ID (common)
    bool readVersion(std::string &outText) {
        std::vector<uint8_t> resp;
        if (!sendAndReceive(0x11, {}, resp, 500)) return false;
        std::ostringstream ss;
        for (auto b : resp) {
            if (b >= 32 && b < 127) ss << (char)b;
            else ss << std::hex << std::setw(2) << std::setfill('0') << (int)b << " ";
        }
        outText = ss.str();
        return true;
    }

    // Expose command table (for UI)
    std::vector<std::string> getCommandList() {
        init_command_map();
        std::vector<std::string> out;
        for (const auto &ci : g_command_table) {
            if (ci.code == 0xFF) break;
            std::ostringstream ss;
            ss << "0x" << std::hex << std::setw(2) << std::setfill('0') << (int)ci.code << " - " << ci.name;
            if (ci.verified) ss << " (VERIFIED)";
            else ss << " (UNVERIFIED)";
            ss << " - " << ci.note;
            out.push_back(ss.str());
        }
        return out;
    }

    // Generic send raw (advanced)
    bool rawSend(const std::vector<uint8_t>& frame) { return writePort(frame); }

} // namespace CIV

// EOF
