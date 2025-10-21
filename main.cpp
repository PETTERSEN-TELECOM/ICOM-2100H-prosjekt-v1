// main.cpp - Icom IC-2100H Kontrollsenter (Visual Studio project)
// Laget av DATATEKNIKK STUDIOS WEBDESIGNGROUP for PETTERSEN TELECOM SUPPORTSERVICE
// Note: Replace "icom.bmp" with your bitmap in the project folder.

#include "civ.h"
#include <windows.h>
#include <commctrl.h>
#include <vector>
#include <string>
#include <mutex>
#include <thread>
#include <chrono>
#include <fstream>
#include <sstream>
#include <locale>
#include <codecvt>

#pragma comment(lib, "comctl32.lib")

using namespace std;

struct Channel { wstring name; unsigned long frequencyHz; };

static vector<Channel> channels;
static HWND hwndMain = NULL, hwndComboCOM = NULL, hwndListChannels = NULL;
static HWND hwndBtnRead, hwndBtnWrite, hwndBtnEdit, hwndBtnSaveCSV, hwndBtnScan, hwndBtnScanVFO, hwndBtnLang;

static HBRUSH hBrushBackground = CreateSolidBrush(RGB(0, 0, 0));
static HBRUSH hBrushButton = CreateSolidBrush(RGB(0, 180, 0));
static COLORREF textColor = RGB(255, 255, 255);

enum Language { NO, ENG };
static Language currentLang = NO;
struct Texts {
    wstring read, write, edit, saveCSV, scan, scanVFO, langBtn, windowTitle, listName, listFreq;
};
static Texts getTexts(Language lang) {
    if (lang == NO) return { L"Les fra radioen",L"Skriv til radioen",L"Rediger",L"Lagre som CSV",L"Scan",L"Scan VFO",L"ENG",L"IC2100H Kontrollsenter - Analog",L"Navn",L"Frekvens (Hz)" };
    return { L"Read from Radio",L"Write to Radio",L"Edit",L"Save as CSV",L"Scan",L"Scan VFO",L"NO",L"IC2100H Control Center - Analog",L"Name",L"Frequency (Hz)" };
}

// GUI helpers
void populateCOMCombo(HWND hwndCombo) {
    SendMessageW(hwndCombo, CB_RESETCONTENT, 0, 0);
    for (int i = 1; i <= 20; i++) {
        wstring s = L"COM" + to_wstring(i);
        SendMessageW(hwndCombo, CB_ADDSTRING, 0, (LPARAM)s.c_str());
    }
    SendMessageW(hwndCombo, CB_SETCURSEL, 0, 0);
}

void addListViewColumns(HWND hwndList) {
    ListView_DeleteAllItems(hwndList);
    LVCOLUMNW col = { 0 };
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    Texts t = getTexts(currentLang);
    col.cx = 300; col.pszText = const_cast<LPWSTR>(t.listName.c_str()); ListView_InsertColumn(hwndList, 0, &col);
    col.cx = 180; col.pszText = const_cast<LPWSTR>(t.listFreq.c_str()); ListView_InsertColumn(hwndList, 1, &col);
}

void populateChannelList(HWND hwndList) {
    ListView_DeleteAllItems(hwndList);
    for (int i = 0; i < (int)channels.size(); ++i) {
        LVITEMW item = { 0 };
        item.mask = LVIF_TEXT; item.iItem = i;
        item.pszText = const_cast<LPWSTR>(channels[i].name.c_str());
        ListView_InsertItem(hwndList, &item);

        wstring freq = to_wstring(channels[i].frequencyHz);
        ListView_SetItemText(hwndList, i, 1, const_cast<LPWSTR>(freq.c_str()));
    }
}

// Simple CSV
void saveCSVToFile(const string& filename = "channels.csv") {
    ofstream ofs(filename, ios::out | ios::trunc);
    ofs << "Name,FrequencyHz\n";
    wstring_convert<codecvt_utf8<wchar_t>> conv;
    for (auto& ch : channels) {
        ofs << conv.to_bytes(ch.name) << "," << ch.frequencyHz << "\n";
    }
    ofs.close();
}

// WindowProc forward declarations
LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

// Initialize GUI
void initializeGUI(HINSTANCE hInstance, int nCmdShow) {
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES };
    InitCommonControlsEx(&icc);
    const wchar_t CLASS_NAME[] = L"IC2100H_ControlCenter";
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = hBrushBackground;
    wc.lpszClassName = CLASS_NAME;
    RegisterClassW(&wc);

    hwndMain = CreateWindowExW(0, CLASS_NAME, getTexts(currentLang).windowTitle.c_str(),
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 820, 560,
        NULL, NULL, hInstance, NULL);
    if (!hwndMain) { MessageBoxW(NULL, L"Kunne ikke opprette hovedvindu.", L"Feil", MB_OK | MB_ICONERROR); return; }

    ShowWindow(hwndMain, nCmdShow); UpdateWindow(hwndMain);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam; SetTextColor(hdc, textColor); SetBkMode(hdc, TRANSPARENT); return (LRESULT)hBrushBackground;
    }
    case WM_CTLCOLORBTN: {
        HDC hdc = (HDC)wParam; SetTextColor(hdc, textColor); SetBkMode(hdc, OPAQUE); return (LRESULT)hBrushButton;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
        const wchar_t* copy = L" © DATATEKNIKK STUDIOS WEBDESIGNGROUP / PETTERSEN TELECOM SUPPORTSERVICE";
        RECT rect; GetClientRect(hwnd, &rect);
        SIZE ts; GetTextExtentPoint32W(hdc, copy, (int)wcslen(copy), &ts);
        int x = (rect.right - ts.cx) / 2; int y = rect.bottom - ts.cy - 5;
        SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, textColor);
        TextOutW(hdc, x, y, copy, (int)wcslen(copy));
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CREATE: {
        Texts t = getTexts(currentLang);
        hwndComboCOM = CreateWindowExW(0, WC_COMBOBOXW, NULL, CBS_DROPDOWN | CBS_HASSTRINGS | WS_CHILD | WS_VISIBLE, 10, 10, 160, 200, hwnd, (HMENU)101, NULL, NULL);
        populateCOMCombo(hwndComboCOM);

        hwndBtnRead = CreateWindowW(L"BUTTON", t.read.c_str(), WS_CHILD | WS_VISIBLE, 10, 470, 150, 28, hwnd, (HMENU)221, NULL, NULL);
        hwndBtnWrite = CreateWindowW(L"BUTTON", t.write.c_str(), WS_CHILD | WS_VISIBLE, 170, 470, 150, 28, hwnd, (HMENU)222, NULL, NULL);
        hwndBtnEdit = CreateWindowW(L"BUTTON", t.edit.c_str(), WS_CHILD | WS_VISIBLE, 330, 470, 90, 28, hwnd, (HMENU)223, NULL, NULL);
        hwndBtnSaveCSV = CreateWindowW(L"BUTTON", t.saveCSV.c_str(), WS_CHILD | WS_VISIBLE, 430, 470, 120, 28, hwnd, (HMENU)224, NULL, NULL);
        hwndBtnScan = CreateWindowW(L"BUTTON", t.scan.c_str(), WS_CHILD | WS_VISIBLE, 560, 470, 90, 28, hwnd, (HMENU)225, NULL, NULL);
        hwndBtnScanVFO = CreateWindowW(L"BUTTON", t.scanVFO.c_str(), WS_CHILD | WS_VISIBLE, 660, 470, 90, 28, hwnd, (HMENU)226, NULL, NULL);
        hwndBtnLang = CreateWindowW(L"BUTTON", t.langBtn.c_str(), WS_CHILD | WS_VISIBLE, 730, 10, 60, 28, hwnd, (HMENU)227, NULL, NULL);

        INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LISTVIEW_CLASSES }; InitCommonControlsEx(&icc);
        hwndListChannels = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, NULL, WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 10, 50, 780, 400, hwnd, (HMENU)102, NULL, NULL);
        addListViewColumns(hwndListChannels);
        populateChannelList(hwndListChannels);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        Texts t = getTexts(currentLang);
        switch (id) {
        case 221: { // Read VFO
            int sel = (int)SendMessageW(hwndComboCOM, CB_GETCURSEL, 0, 0);
            if (sel == CB_ERR) { MessageBoxW(hwnd, L"Velg COM-port først.", L"Feil", MB_OK | MB_ICONERROR); break; }
            wchar_t comName[32]; SendMessageW(hwndComboCOM, CB_GETLBTEXT, sel, (LPARAM)comName);
            if (!CIV::openCOMPort(comName)) { MessageBoxW(hwnd, L"Kunne ikke åpne COM-port.", L"Feil", MB_OK | MB_ICONERROR); break; }
            channels.clear();
            Channel ch;
            if (CIV::readVFO(ch.frequencyHz)) {
                ch.name = L"VFO-A";
                channels.push_back(ch);
                populateChannelList(hwndListChannels);
                MessageBoxW(hwnd, L"VFO lest.", L"Info", MB_OK);
            }
            else MessageBoxW(hwnd, L"Feil ved lesing fra radio.", L"Feil", MB_OK | MB_ICONERROR);
            CIV::closeCOMPort();
            break;
        }
        case 222: { // Write VFO (prompt)
            wchar_t input[64] = { 0 };
            if (DialogBoxParamW(NULL, MAKEINTRESOURCEW(1), hwnd, [](HWND hDlg, UINT msg, WPARAM wp, LPARAM lp)->INT_PTR {
                switch (msg) {
                case WM_INITDIALOG: SetFocus(GetDlgItem(hDlg, 1001)); return FALSE;
                case WM_COMMAND:
                    if (LOWORD(wp) == IDOK) { GetDlgItemTextW(hDlg, 1001, (wchar_t*)lp, 64); EndDialog(hDlg, IDOK); return TRUE; }
                    if (LOWORD(wp) == IDCANCEL) { EndDialog(hDlg, IDCANCEL); return TRUE; }
                }
                return FALSE;
                }, (LPARAM)input) == IDOK) {
                unsigned long freq = (unsigned long)_wtoi(input);
                int sel = (int)SendMessageW(hwndComboCOM, CB_GETCURSEL, 0, 0);
                wchar_t comName[32]; SendMessageW(hwndComboCOM, CB_GETLBTEXT, sel, (LPARAM)comName);
                if (!CIV::openCOMPort(comName)) { MessageBoxW(hwnd, L"Kunne ikke åpne COM-port.", L"Feil", MB_OK | MB_ICONERROR); break; }
                if (CIV::writeVFO(freq)) MessageBoxW(hwnd, L"Frekvens skrevet.", L"Info", MB_OK);
                else MessageBoxW(hwnd, L"Skrivefeil.", L"Feil", MB_OK | MB_ICONERROR);
                CIV::closeCOMPort();
            }
            break;
        }
        case 224: { saveCSVToFile(); MessageBoxW(hwnd, L"CSV lagret.", L"Info", MB_OK); break; }
        case 225: { MessageBoxW(hwnd, L"Scan-start (ikke-implementert i UI).", L"Info", MB_OK); break; }
        case 226: { MessageBoxW(hwnd, L"Scan VFO (ikke-implementert i UI).", L"Info", MB_OK); break; }
        case 227: {
            currentLang = (currentLang == NO ? ENG : NO); Texts nt = getTexts(currentLang);
            SetWindowTextW(hwndMain, nt.windowTitle.c_str());
            SetWindowTextW(hwndBtnRead, nt.read.c_str());
            SetWindowTextW(hwndBtnWrite, nt.write.c_str());
            SetWindowTextW(hwndBtnEdit, nt.edit.c_str());
            SetWindowTextW(hwndBtnSaveCSV, nt.saveCSV.c_str());
            SetWindowTextW(hwndBtnScan, nt.scan.c_str());
            SetWindowTextW(hwndBtnScanVFO, nt.scanVFO.c_str());
            SetWindowTextW(hwndBtnLang, nt.langBtn.c_str());
            addListViewColumns(hwndListChannels);
            populateChannelList(hwndListChannels);
            break;
        }
        }
        return 0;
    }
    case WM_DESTROY: CIV::closeCOMPort(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int nCmdShow) {
    initializeGUI(hInstance, nCmdShow);
    return 0;
}
