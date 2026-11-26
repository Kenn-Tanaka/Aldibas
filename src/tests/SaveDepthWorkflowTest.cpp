#include "ui/MainFrame.h"
#include "ui/JpegDialogInternal.h"
#include <commctrl.h>
#include <fstream>
#include <cstdio>
#include <cstring>

namespace aldibas {
struct SaveDepthWorkflowTestAccess {
    static ImageDocument& doc(MainFrame& frame) { return *frame.document_; }
    static ImageDocument* activeDocument(MainFrame& frame) { return frame.document_; }
    static bool detailed(MainFrame& frame) { return frame.save(false, true); }
    static bool normal(MainFrame& frame) { return frame.save(false, false); }
    static void add(MainFrame& frame, ImageDocument document) { frame.addDocument(std::move(document)); }
    static bool promote(MainFrame& frame) { return frame.document_->promoteTo16Bit(); }
    static bool closeCurrent(MainFrame& frame) { return frame.closeCurrent(); }
    static HWND status(MainFrame& frame) { return frame.status_; }
    static void duplicate(MainFrame& frame) { frame.addDocument(frame.document_->duplicate(), true); }
    static size_t activeIndex(MainFrame& frame) { return frame.tabStore_.activeIndex(); }
    static size_t tabCount(MainFrame& frame) { return frame.tabStore_.size(); }
    static std::string& outputKey(MainFrame& frame, size_t index) {
        return frame.tabStore_.state(index).lastSaveOutputKey;
    }
    static void select(MainFrame& frame, size_t index) {
        frame.tabStore_.select(index);
        frame.document_ = frame.tabStore_.current();
        frame.restoreTab();
    }
    static std::string& lastOutputKey(MainFrame& frame) {
        return frame.tabStore_.state(frame.tabStore_.activeIndex()).lastSaveOutputKey;
    }
};
}
using namespace aldibas;

namespace {
MainFrame* app{};
HWND frame{}, currentPopup{};
int phase{}, ticks{};
bool passed{};
std::filesystem::path folder, input;
std::optional<PngImage> original;
std::vector<std::uint8_t> originalFile;
bool closeWarningDeclined{}, closeWarningAccepted{};
bool duplicatePrecisionWarningShown{}, saveFailureWarningShown{};
int jpegWarnings{}, jpegPreviews{};
bool failurePreviewChanged{};
std::vector<std::uint8_t> jpegPreviewBytes;
std::array<std::filesystem::path, 4> multiClosePaths;
int exitPromptCount{};

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

std::vector<std::uint8_t> bytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    require(bool(file), "read TIFF");
    return {std::istreambuf_iterator<char>(file), {}};
}

std::vector<std::uint8_t> previewBytes(HANDLE handle) {
    LARGE_INTEGER size{}, position{}, zero{};
    require(GetFileSizeEx(handle, &size) && size.QuadPart > 0 && size.QuadPart <= MAXDWORD &&
        SetFilePointerEx(handle, zero, &position, FILE_CURRENT) &&
        SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN), "JPEG preview seek");
    std::vector<std::uint8_t> result(size_t(size.QuadPart));
    DWORD read{};
    require(ReadFile(handle, result.data(), DWORD(result.size()), &read, nullptr) &&
        read == result.size() && SetFilePointerEx(handle, position, nullptr, FILE_BEGIN),
        "JPEG preview read");
    return result;
}

std::uint16_t sample(const ImageBuffer& image, int x, int y, int channel) {
    const auto* p = image.row(y) + size_t(x) * image.pixelBytes() + size_t(channel) * (image.depth / 8);
    if (image.depth == 8) return *p;
    std::uint16_t value{};
    std::memcpy(&value, p, sizeof(value));
    return value;
}

std::uint16_t roundedToEightBit(std::uint16_t value) {
    return std::uint16_t((std::uint32_t(value) + 128) / 257);
}

BOOL CALLBACK findWindows(HWND window, LPARAM) {
    DWORD process{};
    GetWindowThreadProcessId(window, &process);
    if (process != GetCurrentProcessId()) return TRUE;
    wchar_t cls[64]{};
    GetClassNameW(window, cls, 64);
    if (wcscmp(cls, L"Aldibas.Frame") == 0) frame = window;
    if (wcscmp(cls, L"#32770") == 0 && IsWindowVisible(window)) currentPopup = window;
    return TRUE;
}

void assertOriginal(bool saved, int expectedOutputDepth, bool hasConfirmation) {
    const auto& document = SaveDepthWorkflowTestAccess::doc(*app);
    require(document.image().buffer.pixels == original->buffer.pixels &&
        document.image().buffer.depth == 16 && document.image().icc == original->icc &&
        document.image().resolution == original->resolution && document.image().hasAlpha &&
        document.path() == input && document.dirty() == !saved && document.canUndo() &&
        document.canRedo(), "save changed edit buffer, metadata, path or history");
    require(document.tiffOutputDepth == expectedOutputDepth, "TIFF depth setting commit mismatch");
    require((!SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty()) == saved,
        "last successful output key commit mismatch");
    if (!saved) require(bytes(input) == originalFile, "declined save changed TIFF");
    if (hasConfirmation) require(expectedOutputDepth == 0, "declined output choice was committed");
}

void closePopupCommand(int command) {
    HWND popup = currentPopup ? currentPopup : GetLastActivePopup(frame);
    require(popup && popup != frame, "expected modal window missing");
    DWORD process{};
    GetWindowThreadProcessId(popup, &process);
    require(process == GetCurrentProcessId(), "refusing to operate another process window");
    SendMessageW(popup, WM_COMMAND, command, 0);
}

void chooseEightBit(HWND dialog, int editDepth = 16) {
    SendMessageW(GetDlgItem(dialog, 101), BM_CLICK, 0, 0);
    wchar_t description[512]{};
    GetDlgItemTextW(dialog, 100, description, 512);
    const wchar_t* editText = editDepth == 8 ? L"編集: 8 bit/チャンネル" : L"編集: 16 bit/チャンネル";
    require(wcsstr(description, editText) &&
        wcsstr(description, L"出力: 8 bit/チャンネル・4チャンネル") &&
        wcsstr(description, L"アルファ保持"), "output depth description mismatch");
}

void chooseSixteenBit(HWND dialog) {
    SendMessageW(GetDlgItem(dialog, 103), BM_CLICK, 0, 0);
    wchar_t description[512]{};
    GetDlgItemTextW(dialog, 100, description, 512);
    require(wcsstr(description, L"編集: 16 bit/チャンネル") &&
        wcsstr(description, L"出力: 16 bit/チャンネル・4チャンネル") &&
        wcsstr(description, L"アルファ保持"), "16-bit output depth description mismatch");
}

void requireNoPrecisionWarning() {
    const HWND popup = GetLastActivePopup(frame);
    wchar_t title[96]{};
    if (popup) GetWindowTextW(popup, title, 96);
    require(wcscmp(title, L"保存時の出力精度") != 0, "unexpected precision warning");
}

void requireStatusDepth(int depth) {
    wchar_t text[512]{};
    GetWindowTextW(SaveDepthWorkflowTestAccess::status(*app), text, 512);
    require(wcsstr(text, depth == 8 ? L"8 bit" : L"16 bit") != nullptr, "status depth not refreshed");
}

void CALLBACK drive(HWND, UINT, UINT_PTR timer, DWORD) {
    currentPopup = nullptr;
    EnumWindows(findWindows, 0);
    if (!frame) return;
    try {
        require(++ticks < 1200, "save-depth workflow timeout");
        const HWND popup = currentPopup ? currentPopup : GetLastActivePopup(frame);
        wchar_t title[96]{};
        if (popup) GetWindowTextW(popup, title, 96);
        auto& document = SaveDepthWorkflowTestAccess::doc(*app);
        switch (phase) {
        case 0: {
            document.transform(Transform::FlipH);
            document.transform(Transform::FlipV);
            document.undo();
            original = document.image();
            phase = 1;
            const bool result = SaveDepthWorkflowTestAccess::detailed(*app);
            require(!result, "declined precision warning saved image");
            assertOriginal(false, 0, true);
            phase = 4;
            break;
        }
        case 1:
            require(wcscmp(title, L"TIFF保存設定") == 0, "TIFF settings dialog missing");
            phase = 2;
            closePopupCommand(IDOK);
            break;
        case 2:
            require(wcscmp(title, L"TIFF出力設定") == 0, "TIFF output depth dialog missing");
            chooseEightBit(popup);
            phase = 3;
            closePopupCommand(IDOK);
            break;
        case 3: {
            require(wcscmp(title, L"保存時の出力精度") == 0, "precision warning missing");
            wchar_t body[1024]{};
            GetDlgItemTextW(popup, 0xffff, body, 1024);
            require(wcsstr(body, L"16bit") && wcsstr(body, L"8bit"), "precision warning details missing");
            phase = 30;
            closePopupCommand(IDNO);
            break;
        }
        case 4: {
            phase = 5;
            const bool result = SaveDepthWorkflowTestAccess::detailed(*app);
            require(result, "confirmed 8-bit save failed");
            assertOriginal(true, 8, false);
            const auto decoded = WicImageIO{}.load(input);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha, "saved TIFF is not 8-bit RGBA");
            phase = 8;
            break;
        }
        case 5:
            require(wcscmp(title, L"TIFF保存設定") == 0, "second TIFF settings dialog missing");
            phase = 6;
            closePopupCommand(IDOK);
            break;
        case 6:
            require(wcscmp(title, L"TIFF出力設定") == 0, "second TIFF depth dialog missing");
            chooseEightBit(popup);
            phase = 7;
            closePopupCommand(IDOK);
            break;
        case 7:
            require(wcscmp(title, L"保存時の出力精度") == 0, "first successful save was not confirmed");
            phase = 70;
            closePopupCommand(IDYES);
            break;
        case 8: {
            phase = 9;
            const bool result = SaveDepthWorkflowTestAccess::detailed(*app);
            require(result, "repeated confirmed setting save failed");
            assertOriginal(true, 8, false);
            auto decoded = WicImageIO{}.load(input);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha, "repeated TIFF save is not 8-bit RGBA");
            requireNoPrecisionWarning();

            phase = 12;
            const bool fullPrecision = SaveDepthWorkflowTestAccess::detailed(*app);
            require(fullPrecision, "16-bit detailed save failed");
            assertOriginal(true, 16, false);
            decoded = WicImageIO{}.load(input);
            require(decoded.buffer.depth == 16 && decoded.hasAlpha, "selected 16-bit TIFF was not written");
            const auto fullPrecisionKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);

            require(SaveDepthWorkflowTestAccess::normal(*app), "normal save using selected output depth failed");
            assertOriginal(true, 16, false);
            decoded = WicImageIO{}.load(input);
            require(decoded.buffer.depth == 16 && decoded.hasAlpha, "normal save did not reuse 16-bit output depth");
            require(SaveDepthWorkflowTestAccess::lastOutputKey(*app) == fullPrecisionKey,
                "normal save changed the successful output condition");
            const auto savedFullPrecisionFile = bytes(input);
            requireNoPrecisionWarning();

            phase = 15;
            const bool declinedChangedCondition = SaveDepthWorkflowTestAccess::detailed(*app);
            require(!declinedChangedCondition, "changed low-precision output was not declined");
            assertOriginal(true, 16, false);
            require(SaveDepthWorkflowTestAccess::lastOutputKey(*app) == fullPrecisionKey,
                "declined output condition replaced the last successful key");
            require(bytes(input) == savedFullPrecisionFile, "declined output condition replaced the TIFF");
            decoded = WicImageIO{}.load(input);
            require(decoded.buffer.depth == 16 && decoded.hasAlpha, "declined output condition changed TIFF depth");

            phase = 18;
            const bool acceptedChangedCondition = SaveDepthWorkflowTestAccess::detailed(*app);
            require(acceptedChangedCondition, "reconfirmed 8-bit output save failed");
            assertOriginal(true, 8, false);
            require(SaveDepthWorkflowTestAccess::lastOutputKey(*app) != fullPrecisionKey,
                "accepted output condition did not replace the successful key");
            decoded = WicImageIO{}.load(input);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha, "reconfirmed 8-bit TIFF was not written");

            phase = 21;
            const bool sameCondition = SaveDepthWorkflowTestAccess::detailed(*app);
            require(sameCondition, "same-condition detailed save failed");
            assertOriginal(true, 8, false);
            decoded = WicImageIO{}.load(input);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha, "same-condition TIFF save changed output depth");
            requireNoPrecisionWarning();

            const auto closePath = folder / L"close-precision.tif";
            PngImage closeSource{ImageBuffer(4, 2, 8), true, {}};
            for (int y = 0; y < closeSource.buffer.height; ++y)
                for (int x = 0; x < closeSource.buffer.width; ++x)
                    for (int c = 0; c < 4; ++c)
                        closeSource.buffer.row(y)[size_t(x) * 4 + c] = std::uint8_t(
                            c == 3 ? 255 : (x * 41 + y * 17 + c * 23 + 9));
            WicImageIO io;
            io.save(closePath, closeSource);
            SaveDepthWorkflowTestAccess::add(*app,
                ImageDocument(io.load(closePath), closePath, 64ull * 1024 * 1024));
            require(SaveDepthWorkflowTestAccess::doc(*app).image().buffer.depth == 8 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == closePath,
                "close-time fixture was not activated");

            phase = 24;
            require(SaveDepthWorkflowTestAccess::detailed(*app), "initial 8-bit close fixture save failed");
            require(!SaveDepthWorkflowTestAccess::doc(*app).dirty() &&
                SaveDepthWorkflowTestAccess::doc(*app).tiffOutputDepth == 8,
                "initial close fixture save did not retain the selected 8-bit output");
            const auto closeSavedFile = bytes(closePath);
            const auto closeSavedKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            require(SaveDepthWorkflowTestAccess::promote(*app), "close fixture promotion failed");
            SaveDepthWorkflowTestAccess::doc(*app).transform(Transform::FlipH);
            require(SaveDepthWorkflowTestAccess::doc(*app).image().buffer.depth == 16 &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty(),
                "promoted close fixture is not dirty 16-bit");
            const PngImage closeExpected = SaveDepthWorkflowTestAccess::doc(*app).image();

            phase = 27;
            require(!SaveDepthWorkflowTestAccess::closeCurrent(*app),
                "declining close-time precision warning closed the document");
            require(closeWarningDeclined, "close-time precision warning was not shown on first attempt");
            require(SaveDepthWorkflowTestAccess::activeDocument(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == closePath &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty() &&
                SaveDepthWorkflowTestAccess::doc(*app).tiffOutputDepth == 8,
                "declined close-time save changed document state");
            require(SaveDepthWorkflowTestAccess::lastOutputKey(*app) == closeSavedKey &&
                bytes(closePath) == closeSavedFile,
                "declined close-time save changed output file or successful condition");

            phase = 30;
            require(!SaveDepthWorkflowTestAccess::closeCurrent(*app),
                "canceling the close prompt closed the document");
            require(SaveDepthWorkflowTestAccess::activeDocument(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == closePath &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty() &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app) == closeSavedKey &&
                bytes(closePath) == closeSavedFile,
                "canceling the close prompt changed document or file state");

            phase = 32;
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app),
                "accepting close-time precision warning did not close the document");
            require(closeWarningAccepted, "close-time precision warning was not shown on retry");
            require(SaveDepthWorkflowTestAccess::activeDocument(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input,
                "closing the active tab did not restore the preceding document");
            decoded = io.load(closePath);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha &&
                bytes(closePath) != closeSavedFile,
                "accepted close-time save did not update the TIFF as 8-bit RGBA");
            for (int y = 0; y < decoded.buffer.height; ++y)
                for (int x = 0; x < decoded.buffer.width; ++x)
                    for (int c = 0; c < 4; ++c)
                        require(sample(decoded.buffer, x, y, c) ==
                            roundedToEightBit(sample(closeExpected.buffer, x, y, c)),
                            "close-time save pixels differ from rounded 16-bit edit state");

            const auto pngPath = folder / L"normal-depth.png";
            io.save(pngPath, *original);
            SaveDepthWorkflowTestAccess::add(*app,
                ImageDocument(io.load(pngPath), pngPath, 64ull * 1024 * 1024));
            phase = 80;
            require(SaveDepthWorkflowTestAccess::detailed(*app), "initial PNG 8-bit save failed");
            auto& pngDocument = SaveDepthWorkflowTestAccess::doc(*app);
            require(pngDocument.pngOutputDepth == 8 && pngDocument.image().buffer.depth == 16 &&
                !pngDocument.dirty() && !SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(),
                "PNG depth choice or confirmation was not committed");
            const auto pngKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            pngDocument.transform(Transform::FlipH);
            const auto pngExpected = pngDocument.image();
            const auto pngBefore = bytes(pngPath);
            require(pngDocument.dirty() && pngDocument.canUndo(), "PNG edit fixture was not dirty");
            phase = 84;
            require(SaveDepthWorkflowTestAccess::normal(*app), "normal PNG save failed");
            requireNoPrecisionWarning();
            require(!pngDocument.dirty() && pngDocument.canUndo() && pngDocument.path() == pngPath &&
                pngDocument.pngOutputDepth == 8 && pngDocument.image().buffer.depth == 16 &&
                pngDocument.image().buffer.pixels == pngExpected.buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app) == pngKey && bytes(pngPath) != pngBefore,
                "normal PNG save changed editing state or failed to reuse the selected condition");
            decoded = io.load(pngPath);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha, "normal PNG output was not 8-bit RGBA");
            for (int y = 0; y < decoded.buffer.height; ++y)
                for (int x = 0; x < decoded.buffer.width; ++x)
                    for (int c = 0; c < 4; ++c)
                        require(sample(decoded.buffer, x, y, c) ==
                            roundedToEightBit(sample(pngExpected.buffer, x, y, c)),
                            "normal PNG pixels differ from the 16-bit edit state");
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input,
                "closing saved PNG did not restore source tab");

            const auto jpegPath = folder / L"normal-preview.jpg";
            io.save(jpegPath, *original);
            SaveDepthWorkflowTestAccess::add(*app,
                ImageDocument(*original, jpegPath, 64ull * 1024 * 1024));
            auto& jpegDocument = SaveDepthWorkflowTestAccess::doc(*app);
            jpegDocument.transform(Transform::FlipH);
            const auto jpegImage = jpegDocument.image();
            const auto jpegBefore = bytes(jpegPath);
            const auto jpegDirectoryEntries = std::distance(std::filesystem::directory_iterator(folder),
                std::filesystem::directory_iterator{});
            const auto jpegOptions = jpegDocument.jpegOptions;
            require(jpegDocument.dirty() && jpegDocument.canUndo() &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(), "JPEG fixture state");
            phase = 85;
            require(!SaveDepthWorkflowTestAccess::normal(*app), "canceled JPEG preview saved");
            require(jpegWarnings == 1 && jpegPreviews == 1 && bytes(jpegPath) == jpegBefore &&
                jpegDocument.dirty() && jpegDocument.canUndo() && jpegDocument.path() == jpegPath &&
                jpegDocument.image().buffer.pixels == jpegImage.buffer.pixels &&
                jpegDocument.image().buffer.depth == 16 && jpegDocument.image().hasAlpha &&
                jpegDocument.jpegOptions.quality == jpegOptions.quality &&
                jpegDocument.jpegOptions.sampling == jpegOptions.sampling &&
                jpegDocument.jpegOptions.progressive == jpegOptions.progressive &&
                jpegDocument.jpegOptions.background == jpegOptions.background &&
                jpegDirectoryEntries == std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator{}) &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(),
                "canceled JPEG preview changed output, document, or confirmation state");
            phase = 87;
            require(SaveDepthWorkflowTestAccess::normal(*app), "JPEG retry failed");
            require(jpegWarnings == 2 && jpegPreviews == 2 && bytes(jpegPath) == jpegPreviewBytes &&
                !jpegDocument.dirty() && jpegDocument.canUndo() && jpegDocument.path() == jpegPath &&
                jpegDocument.image().buffer.pixels == jpegImage.buffer.pixels &&
                jpegDocument.image().buffer.depth == 16 && !SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(),
                "JPEG retry did not publish the preview or preserve edit state");
            const auto jpegKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            jpegDocument.transform(Transform::FlipV);
            const auto jpegRepeatImage = jpegDocument.image();
            phase = 89;
            require(SaveDepthWorkflowTestAccess::normal(*app), "JPEG repeated normal save failed");
            require(jpegWarnings == 2 && jpegPreviews == 3 && bytes(jpegPath) == jpegPreviewBytes &&
                !jpegDocument.dirty() && jpegDocument.canUndo() &&
                jpegDocument.image().buffer.pixels == jpegRepeatImage.buffer.pixels &&
                jpegDocument.image().buffer.depth == 16 && SaveDepthWorkflowTestAccess::lastOutputKey(*app) == jpegKey,
                "JPEG repeated save did not reuse confirmation and publish its preview");
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input, "closing saved JPEG failed");

            const auto lockedJpegPath = folder / L"locked-preview.jpg";
            io.save(lockedJpegPath, *original);
            SaveDepthWorkflowTestAccess::add(*app,
                ImageDocument(*original, lockedJpegPath, 64ull * 1024 * 1024));
            auto& lockedJpeg = SaveDepthWorkflowTestAccess::doc(*app);
            lockedJpeg.transform(Transform::FlipH);
            const auto lockedImage = lockedJpeg.image();
            const auto lockedBefore = bytes(lockedJpegPath);
            const auto lockedOptions = lockedJpeg.jpegOptions;
            const auto lockedCount = std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator{});
            HANDLE jpegLock = CreateFileW(lockedJpegPath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            require(jpegLock != INVALID_HANDLE_VALUE, "JPEG target lock failed");
            phase = 95;
            bool jpegPublishFailed{};
            try { (void)SaveDepthWorkflowTestAccess::normal(*app); }
            catch (const std::exception&) { jpegPublishFailed = true; }
            CloseHandle(jpegLock);
            require(jpegPublishFailed && phase == 99 && failurePreviewChanged && bytes(lockedJpegPath) == lockedBefore &&
                lockedJpeg.dirty() && lockedJpeg.canUndo() && lockedJpeg.path() == lockedJpegPath &&
                lockedJpeg.image().buffer.depth == 16 && lockedJpeg.image().buffer.pixels == lockedImage.buffer.pixels &&
                lockedJpeg.jpegOptions.quality == lockedOptions.quality &&
                lockedJpeg.jpegOptions.sampling == lockedOptions.sampling &&
                lockedJpeg.jpegOptions.progressive == lockedOptions.progressive &&
                lockedJpeg.jpegOptions.background == lockedOptions.background &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty() &&
                lockedCount == std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator{}),
                "failed JPEG preview publication changed file, document, options, or confirmation");
            phase = 97;
            require(SaveDepthWorkflowTestAccess::normal(*app), "JPEG preview publication retry failed");
            require(bytes(lockedJpegPath) == jpegPreviewBytes && !lockedJpeg.dirty() && lockedJpeg.canUndo() &&
                lockedJpeg.path() == lockedJpegPath && lockedJpeg.image().buffer.depth == 16 &&
                lockedJpeg.image().buffer.pixels == lockedImage.buffer.pixels &&
                lockedJpeg.jpegOptions.quality == lockedOptions.quality &&
                !SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(),
                "JPEG publication retry did not publish preview or preserve document");
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input, "closing retried JPEG failed");

            const auto opaquePath = folder / L"normal-opaque.jpg";
            auto opaqueImage = *original;
            opaqueImage.hasAlpha = false;
            for (int y = 0; y < opaqueImage.buffer.height; ++y)
                for (int x = 0; x < opaqueImage.buffer.width; ++x) {
                    const std::uint16_t alpha = 65535;
                    std::memcpy(opaqueImage.buffer.row(y) + size_t(x) * 8 + 6, &alpha, sizeof(alpha));
                }
            io.save(opaquePath, opaqueImage);
            SaveDepthWorkflowTestAccess::add(*app,
                ImageDocument(opaqueImage, opaquePath, 64ull * 1024 * 1024));
            auto& opaqueDocument = SaveDepthWorkflowTestAccess::doc(*app);
            opaqueDocument.transform(Transform::FlipH);
            const auto opaqueEdited = opaqueDocument.image();
            const auto opaqueBefore = bytes(opaquePath);
            phase = 91;
            require(!SaveDepthWorkflowTestAccess::normal(*app), "declined opaque JPEG save succeeded");
            require(opaqueDocument.dirty() && opaqueDocument.canUndo() && opaqueDocument.path() == opaquePath &&
                opaqueDocument.image().buffer.pixels == opaqueEdited.buffer.pixels &&
                opaqueDocument.image().buffer.depth == 16 && !opaqueDocument.image().hasAlpha &&
                bytes(opaquePath) == opaqueBefore && SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(),
                "declined opaque JPEG save changed document, file, or confirmation state");
            phase = 92;
            require(SaveDepthWorkflowTestAccess::normal(*app), "opaque JPEG retry failed");
            require(!opaqueDocument.dirty() && opaqueDocument.canUndo() && opaqueDocument.path() == opaquePath &&
                opaqueDocument.image().buffer.depth == 16 && opaqueDocument.image().buffer.pixels == opaqueEdited.buffer.pixels &&
                !SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(), "opaque JPEG retry changed edit state");
            auto opaqueKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            auto opaqueReference = folder / L"normal-opaque-reference.jpg";
            io.save(opaqueReference, opaqueDocument.image(), false, opaqueDocument.jpegOptions);
            require(bytes(opaquePath) == bytes(opaqueReference), "opaque JPEG output differs from selected encoder settings");
            opaqueDocument.transform(Transform::FlipV);
            const auto opaqueRepeated = opaqueDocument.image();
            phase = 93;
            require(SaveDepthWorkflowTestAccess::normal(*app), "opaque JPEG repeat failed");
            require(!opaqueDocument.dirty() && opaqueDocument.canUndo() && opaqueDocument.path() == opaquePath &&
                opaqueDocument.image().buffer.depth == 16 && opaqueDocument.image().buffer.pixels == opaqueRepeated.buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app) == opaqueKey, "opaque JPEG repeat changed edit state");
            io.save(opaqueReference, opaqueDocument.image(), false, opaqueDocument.jpegOptions);
            require(bytes(opaquePath) == bytes(opaqueReference), "opaque JPEG repeat output differs from encoder");
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input, "closing opaque JPEG failed");

            const auto webpPath = folder / L"normal-depth.webp";
            io.save(webpPath, *original);
            SaveDepthWorkflowTestAccess::add(*app,
                ImageDocument(*original, webpPath, 64ull * 1024 * 1024));
            auto& webpDocument = SaveDepthWorkflowTestAccess::doc(*app);
            webpDocument.webpOptions.lossless = true;
            webpDocument.transform(Transform::FlipH);
            const auto webpImage = webpDocument.image();
            const auto webpBefore = bytes(webpPath);
            const auto webpCount = std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator{});
            phase = 100;
            require(!SaveDepthWorkflowTestAccess::normal(*app), "declined WebP save succeeded");
            require(webpDocument.dirty() && webpDocument.canUndo() && webpDocument.path() == webpPath &&
                webpDocument.image().buffer.depth == 16 && webpDocument.image().buffer.pixels == webpImage.buffer.pixels &&
                webpDocument.webpOptions.lossless && bytes(webpPath) == webpBefore &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(), "declined WebP save changed state");
            HANDLE webpLock = CreateFileW(webpPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            require(webpLock != INVALID_HANDLE_VALUE, "WebP target lock failed");
            phase = 101;
            bool webpFailed{};
            try { (void)SaveDepthWorkflowTestAccess::normal(*app); }
            catch (const std::exception&) { webpFailed = true; }
            CloseHandle(webpLock);
            require(webpFailed && phase == 102 && webpDocument.dirty() && webpDocument.canUndo() &&
                webpDocument.path() == webpPath && webpDocument.image().buffer.depth == 16 &&
                webpDocument.image().buffer.pixels == webpImage.buffer.pixels && webpDocument.webpOptions.lossless &&
                bytes(webpPath) == webpBefore && SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty() &&
                webpCount == std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator{}),
                "failed WebP save changed file, document, settings, or confirmation");
            phase = 103;
            require(SaveDepthWorkflowTestAccess::normal(*app), "WebP retry failed");
            require(!webpDocument.dirty() && webpDocument.canUndo() && webpDocument.path() == webpPath &&
                webpDocument.image().buffer.depth == 16 && webpDocument.image().buffer.pixels == webpImage.buffer.pixels &&
                webpDocument.webpOptions.lossless && !SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(),
                "WebP retry changed edit state or failed to commit confirmation");
            const auto webpKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            const auto webpReference = folder / L"normal-reference.webp";
            io.save(webpReference, webpDocument.image(), false, {}, 1, webpDocument.webpOptions);
            require(bytes(webpPath) == bytes(webpReference), "WebP output differs from selected settings");
            decoded = io.load(webpPath);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha, "WebP output is not 8-bit RGBA");
            for (int y = 0; y < decoded.buffer.height; ++y)
                for (int x = 0; x < decoded.buffer.width; ++x)
                    for (int c = 0; c < 4; ++c)
                        require(sample(decoded.buffer, x, y, c) == (sample(webpImage.buffer, x, y, c) >> 8),
                            "lossless WebP output differs from its 8-bit input, including hidden RGB");
            webpDocument.transform(Transform::FlipV);
            const auto webpRepeatImage = webpDocument.image();
            phase = 105;
            require(SaveDepthWorkflowTestAccess::normal(*app), "WebP repeated save failed");
            require(!webpDocument.dirty() && webpDocument.canUndo() && webpDocument.path() == webpPath &&
                webpDocument.image().buffer.depth == 16 && webpDocument.image().buffer.pixels == webpRepeatImage.buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app) == webpKey, "WebP repeat changed document or confirmation");
            io.save(webpReference, webpDocument.image(), false, {}, 1, webpDocument.webpOptions);
            require(bytes(webpPath) == bytes(webpReference), "WebP repeated output differs from selected settings");
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input, "closing saved WebP failed");

            const auto bmpPath = folder / L"normal-depth.bmp";
            io.save(bmpPath, *original);
            SaveDepthWorkflowTestAccess::add(*app,
                ImageDocument(*original, bmpPath, 64ull * 1024 * 1024));
            auto& bmpDocument = SaveDepthWorkflowTestAccess::doc(*app);
            bmpDocument.transform(Transform::FlipH);
            const auto bmpImage = bmpDocument.image();
            const auto bmpBefore = bytes(bmpPath);
            phase = 110;
            require(!SaveDepthWorkflowTestAccess::normal(*app), "declined BMP save succeeded");
            require(bmpDocument.dirty() && bmpDocument.canUndo() && bmpDocument.path() == bmpPath &&
                bmpDocument.image().buffer.depth == 16 && bmpDocument.image().buffer.pixels == bmpImage.buffer.pixels &&
                bmpDocument.image().hasAlpha && bytes(bmpPath) == bmpBefore &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(), "declined BMP save changed state");
            phase = 111;
            require(SaveDepthWorkflowTestAccess::normal(*app), "BMP retry failed");
            require(!bmpDocument.dirty() && bmpDocument.canUndo() && bmpDocument.path() == bmpPath &&
                bmpDocument.image().buffer.depth == 16 && bmpDocument.image().buffer.pixels == bmpImage.buffer.pixels &&
                !SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(), "BMP retry changed edit state");
            const auto bmpKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            const auto bmpReference = folder / L"normal-reference.bmp";
            io.save(bmpReference, bmpDocument.image());
            require(bytes(bmpPath) == bytes(bmpReference), "BMP output differs from same encoder settings");
            decoded = io.load(bmpPath);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha &&
                decoded.buffer.width == bmpImage.buffer.width && decoded.buffer.height == bmpImage.buffer.height,
                "BMP output format mismatch");
            bmpDocument.transform(Transform::FlipV);
            const auto bmpRepeatImage = bmpDocument.image();
            phase = 112;
            require(SaveDepthWorkflowTestAccess::normal(*app), "BMP repeated save failed");
            require(!bmpDocument.dirty() && bmpDocument.canUndo() && bmpDocument.path() == bmpPath &&
                bmpDocument.image().buffer.depth == 16 && bmpDocument.image().buffer.pixels == bmpRepeatImage.buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app) == bmpKey, "BMP repeat changed document or confirmation");
            io.save(bmpReference, bmpDocument.image());
            require(bytes(bmpPath) == bytes(bmpReference), "BMP repeated output differs from same encoder settings");
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input, "closing saved BMP failed");

            const auto depthUndoPath = folder / L"undo-depth.tif";
            io.save(depthUndoPath, closeSource);
            SaveDepthWorkflowTestAccess::add(*app,
                ImageDocument(io.load(depthUndoPath), depthUndoPath, 64ull * 1024 * 1024));
            auto& depthUndo = SaveDepthWorkflowTestAccess::doc(*app);
            requireStatusDepth(8);
            phase = 128;
            SendMessageW(frame, WM_COMMAND, 927, 0);
            require(depthUndo.canUndo() && depthUndo.image().buffer.depth == 16, "depth history promotion failed");
            requireStatusDepth(16);
            const auto promotedImage = depthUndo.image();
            phase = 120;
            require(SaveDepthWorkflowTestAccess::detailed(*app), "depth history initial 8-bit save failed");
            const auto promotedKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            require(!promotedKey.empty() && depthUndo.tiffOutputDepth == 8 && !depthUndo.dirty(),
                "depth history initial condition not committed");
            SendMessageW(frame, WM_COMMAND, 116, 0);
            require(depthUndo.image().buffer.depth == 8 && depthUndo.canRedo(), "depth history UI undo failed");
            requireStatusDepth(8);
            SendMessageW(frame, WM_COMMAND, 117, 0);
            require(depthUndo.image().buffer.depth == 16, "depth history UI redo failed");
            requireStatusDepth(16);
            phase = 126;
            require(SaveDepthWorkflowTestAccess::normal(*app) &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app) == promotedKey,
                "undo/redo without an intervening save lost the successful condition");
            SendMessageW(frame, WM_COMMAND, 116, 0);
            require(depthUndo.image().buffer.depth == 8 && depthUndo.canRedo(), "depth history undo did not restore 8-bit state");
            requireStatusDepth(8);
            const auto eightImage = depthUndo.image();
            phase = 123;
            require(SaveDepthWorkflowTestAccess::normal(*app), "8-bit state save failed");
            const auto eightKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            require(eightKey != promotedKey && depthUndo.canRedo() && !depthUndo.dirty() &&
                depthUndo.image().buffer.pixels == eightImage.buffer.pixels &&
                io.load(depthUndoPath).buffer.depth == 8, "8-bit save did not preserve redo or replace condition");
            const auto depthBeforeDecline = bytes(depthUndoPath);
            SendMessageW(frame, WM_COMMAND, 117, 0);
            require(depthUndo.image().buffer.depth == 16 && depthUndo.canUndo() &&
                depthUndo.image().buffer.pixels == promotedImage.buffer.pixels,
                "depth history redo did not restore 16-bit state");
            requireStatusDepth(16);
            phase = 124;
            require(!SaveDepthWorkflowTestAccess::normal(*app), "redo warning decline saved");
            require(depthUndo.dirty() && depthUndo.canUndo() && depthUndo.image().buffer.depth == 16 &&
                depthUndo.image().buffer.pixels == promotedImage.buffer.pixels && depthUndo.path() == depthUndoPath &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app) == eightKey && bytes(depthUndoPath) == depthBeforeDecline,
                "declining after depth redo changed document, file, or confirmation");
            phase = 125;
            require(SaveDepthWorkflowTestAccess::normal(*app), "depth redo save retry failed");
            require(!depthUndo.dirty() && depthUndo.canUndo() && depthUndo.image().buffer.depth == 16 &&
                depthUndo.image().buffer.pixels == promotedImage.buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app) == promotedKey && io.load(depthUndoPath).buffer.depth == 8,
                "depth redo retry did not commit correct condition");
            phase = 126;
            require(SaveDepthWorkflowTestAccess::normal(*app), "same depth redo condition save failed");
            require(SaveDepthWorkflowTestAccess::lastOutputKey(*app) == promotedKey && depthUndo.canUndo(),
                "repeat after depth redo changed confirmation or history");
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input, "closing depth history fixture failed");

            const auto multiSourceBefore = bytes(input);
            const auto multiSourceKey = SaveDepthWorkflowTestAccess::lastOutputKey(*app);
            std::array<std::filesystem::path, 4> multiPaths;
            std::array<std::vector<std::uint8_t>, 4> multiBefore;
            std::array<std::optional<PngImage>, 4> multiImages;
            for (size_t i = 0; i < multiPaths.size(); ++i) {
                multiPaths[i] = folder / (L"multi-close-" + std::to_wstring(i) + L".tif");
                multiClosePaths[i] = multiPaths[i];
                std::filesystem::copy_file(input, multiPaths[i], std::filesystem::copy_options::overwrite_existing);
                multiBefore[i] = bytes(multiPaths[i]);
                SaveDepthWorkflowTestAccess::add(*app,
                    ImageDocument(*original, multiPaths[i], 64ull * 1024 * 1024));
                auto& doc = SaveDepthWorkflowTestAccess::doc(*app);
                doc.tiffOutputDepth = 8;
                doc.transform(Transform::FlipH);
                multiImages[i] = doc.image();
                require(doc.dirty() && doc.canUndo(), "multi-close fixture is not dirty");
            }
            require(SaveDepthWorkflowTestAccess::tabCount(*app) == 5, "multi-close fixture tab count");
            SaveDepthWorkflowTestAccess::select(*app, 1);
            phase = 130;
            SendMessageW(frame, WM_COMMAND, 197, 0);
            require(IsWindow(frame) && SaveDepthWorkflowTestAccess::tabCount(*app) == 3 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == multiPaths[2] &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty() && SaveDepthWorkflowTestAccess::doc(*app).canUndo() &&
                SaveDepthWorkflowTestAccess::doc(*app).image().buffer.pixels == multiImages[2]->buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty() &&
                bytes(multiPaths[0]) != multiBefore[0] && bytes(multiPaths[1]) == multiBefore[1] &&
                bytes(multiPaths[2]) == multiBefore[2] && bytes(multiPaths[3]) == multiBefore[3] &&
                bytes(input) == multiSourceBefore && SaveDepthWorkflowTestAccess::outputKey(*app, 0) == multiSourceKey,
                "save/discard/cancel multi-close did not preserve remaining documents and files");
            decoded = io.load(multiPaths[0]);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha, "multi-close saved output format");
            for (int y = 0; y < decoded.buffer.height; ++y)
                for (int x = 0; x < decoded.buffer.width; ++x)
                    for (int c = 0; c < 4; ++c)
                        require(sample(decoded.buffer, x, y, c) == roundedToEightBit(sample(multiImages[0]->buffer, x, y, c)),
                            "multi-close saved pixels differ from edit state");
            SaveDepthWorkflowTestAccess::select(*app, 2);
            require(SaveDepthWorkflowTestAccess::doc(*app).path() == multiPaths[3] &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty() && SaveDepthWorkflowTestAccess::doc(*app).canUndo() &&
                SaveDepthWorkflowTestAccess::doc(*app).image().buffer.pixels == multiImages[3]->buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(), "unprocessed multi-close tab changed");
            phase = 134;
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app), "discard unprocessed multi-close tab failed");
            phase = 135;
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app), "discard canceled multi-close tab failed");
            require(SaveDepthWorkflowTestAccess::tabCount(*app) == 1 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input &&
                bytes(multiPaths[2]) == multiBefore[2] && bytes(multiPaths[3]) == multiBefore[3],
                "multi-close cleanup changed discarded files or source tab");

            for (size_t i = 0; i < multiPaths.size(); ++i) {
                multiPaths[i] = folder / (L"multi-exit-" + std::to_wstring(i) + L".tif");
                multiClosePaths[i] = multiPaths[i];
                std::filesystem::copy_file(input, multiPaths[i], std::filesystem::copy_options::overwrite_existing);
                multiBefore[i] = bytes(multiPaths[i]);
                SaveDepthWorkflowTestAccess::add(*app,
                    ImageDocument(*original, multiPaths[i], 64ull * 1024 * 1024));
                auto& doc = SaveDepthWorkflowTestAccess::doc(*app);
                doc.tiffOutputDepth = 8;
                doc.transform(Transform::FlipV);
                multiImages[i] = doc.image();
                require(doc.dirty() && doc.canUndo(), "multi-exit fixture is not dirty");
            }
            require(SaveDepthWorkflowTestAccess::tabCount(*app) == 5, "multi-exit fixture tab count");
            SaveDepthWorkflowTestAccess::select(*app, 1);
            phase = 140;
            SendMessageW(frame, WM_CLOSE, 0, 0);
            require(IsWindow(frame) && SaveDepthWorkflowTestAccess::tabCount(*app) == 3 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == multiPaths[2] &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty() && SaveDepthWorkflowTestAccess::doc(*app).canUndo() &&
                SaveDepthWorkflowTestAccess::doc(*app).image().buffer.pixels == multiImages[2]->buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty() &&
                bytes(multiPaths[0]) == multiBefore[0] && bytes(multiPaths[1]) != multiBefore[1] &&
                bytes(multiPaths[2]) == multiBefore[2] && bytes(multiPaths[3]) == multiBefore[3] &&
                bytes(input) == multiSourceBefore && SaveDepthWorkflowTestAccess::outputKey(*app, 0) == multiSourceKey,
                "discard/save/cancel multi-exit did not preserve remaining documents and files");
            decoded = io.load(multiPaths[1]);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha, "multi-exit saved output format");
            for (int y = 0; y < decoded.buffer.height; ++y)
                for (int x = 0; x < decoded.buffer.width; ++x)
                    for (int c = 0; c < 4; ++c)
                        require(sample(decoded.buffer, x, y, c) == roundedToEightBit(sample(multiImages[1]->buffer, x, y, c)),
                            "multi-exit saved pixels differ from edit state");
            SaveDepthWorkflowTestAccess::select(*app, 2);
            require(SaveDepthWorkflowTestAccess::doc(*app).path() == multiPaths[3] &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty() && SaveDepthWorkflowTestAccess::doc(*app).canUndo() &&
                SaveDepthWorkflowTestAccess::doc(*app).image().buffer.pixels == multiImages[3]->buffer.pixels &&
                SaveDepthWorkflowTestAccess::lastOutputKey(*app).empty(), "unprocessed multi-exit tab changed");
            phase = 144;
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app), "discard unprocessed multi-exit tab failed");
            phase = 145;
            require(SaveDepthWorkflowTestAccess::closeCurrent(*app), "discard canceled multi-exit tab failed");
            require(IsWindow(frame) && SaveDepthWorkflowTestAccess::tabCount(*app) == 1 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input &&
                bytes(multiPaths[2]) == multiBefore[2] && bytes(multiPaths[3]) == multiBefore[3],
                "multi-exit cleanup changed discarded files or source tab");

            const size_t sourceTab = SaveDepthWorkflowTestAccess::activeIndex(*app);
            const auto sourceKey = SaveDepthWorkflowTestAccess::outputKey(*app, sourceTab);
            const auto duplicatePath = folder / L"duplicate-depth.tif";
            SaveDepthWorkflowTestAccess::duplicate(*app);
            const size_t duplicateTab = SaveDepthWorkflowTestAccess::activeIndex(*app);
            require(SaveDepthWorkflowTestAccess::tabCount(*app) == 2 && duplicateTab != sourceTab,
                "duplicate did not create an independent tab");
            require(SaveDepthWorkflowTestAccess::outputKey(*app, duplicateTab).empty(),
                "duplicate inherited the source tab's precision confirmation");
            SaveDepthWorkflowTestAccess::doc(*app).markSaved(duplicatePath);

            phase = 36;
            require(SaveDepthWorkflowTestAccess::detailed(*app), "duplicate's first 8-bit save failed");
            require(duplicatePrecisionWarningShown &&
                !SaveDepthWorkflowTestAccess::outputKey(*app, duplicateTab).empty() &&
                SaveDepthWorkflowTestAccess::outputKey(*app, sourceTab) == sourceKey &&
                !SaveDepthWorkflowTestAccess::doc(*app).dirty(),
                "duplicate save did not keep confirmation state tab-local");
            decoded = io.load(duplicatePath);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha,
                "duplicate's first save did not produce 8-bit RGBA");

            SaveDepthWorkflowTestAccess::select(*app, sourceTab);
            require(SaveDepthWorkflowTestAccess::doc(*app).path() == input &&
                SaveDepthWorkflowTestAccess::outputKey(*app, sourceTab) == sourceKey,
                "switching back changed the source tab's saved condition");
            phase = 40;
            require(SaveDepthWorkflowTestAccess::detailed(*app), "source tab repeat save failed");
            requireNoPrecisionWarning();

            SaveDepthWorkflowTestAccess::select(*app, duplicateTab);
            require(SaveDepthWorkflowTestAccess::doc(*app).path() == duplicatePath,
                "switching to the duplicate restored the wrong document");
            const auto duplicateKey = SaveDepthWorkflowTestAccess::outputKey(*app, duplicateTab);
            phase = 43;
            require(SaveDepthWorkflowTestAccess::detailed(*app), "duplicate tab repeat save failed");
            require(SaveDepthWorkflowTestAccess::outputKey(*app, duplicateTab) == duplicateKey &&
                SaveDepthWorkflowTestAccess::outputKey(*app, sourceTab) == sourceKey,
                "saving duplicate tab changed another tab's confirmation state");
            requireNoPrecisionWarning();

            SaveDepthWorkflowTestAccess::select(*app, sourceTab);
            phase = 46;
            require(SaveDepthWorkflowTestAccess::detailed(*app),
                "source full-precision save before failure test failed");
            assertOriginal(true, 16, false);
            const auto sourceFullPrecisionKey = SaveDepthWorkflowTestAccess::outputKey(*app, sourceTab);
            const auto sourceFullPrecisionFile = bytes(input);
            HANDLE lock = CreateFileW(input.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            require(lock != INVALID_HANDLE_VALUE, "could not lock source TIFF destination");

            phase = 49;
            bool failedAfterConfirmation{};
            try {
                (void)SaveDepthWorkflowTestAccess::detailed(*app);
            } catch (const std::exception&) {
                failedAfterConfirmation = true;
            }
            CloseHandle(lock);
            require(failedAfterConfirmation && saveFailureWarningShown,
                "locked TIFF save did not fail after showing the precision warning");
            assertOriginal(true, 16, false);
            require(SaveDepthWorkflowTestAccess::outputKey(*app, sourceTab) == sourceFullPrecisionKey &&
                bytes(input) == sourceFullPrecisionFile,
                "failed low-precision save changed the TIFF or successful output key");

            phase = 52;
            require(SaveDepthWorkflowTestAccess::detailed(*app),
                "retry after failed low-precision save failed");
            assertOriginal(true, 8, false);
            require(SaveDepthWorkflowTestAccess::outputKey(*app, sourceTab) != sourceFullPrecisionKey,
                "successful retry did not commit the new output condition");
            decoded = io.load(input);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha,
                "successful retry after save failure did not produce 8-bit RGBA");

            SaveDepthWorkflowTestAccess::select(*app, duplicateTab);
            SaveDepthWorkflowTestAccess::doc(*app).transform(Transform::FlipV);
            const auto duplicateBeforeExit = bytes(duplicatePath);
            const auto thirdPath = folder / L"third-depth.tif";
            SaveDepthWorkflowTestAccess::duplicate(*app);
            const size_t thirdTab = SaveDepthWorkflowTestAccess::activeIndex(*app);
            require(SaveDepthWorkflowTestAccess::tabCount(*app) == 3 &&
                thirdTab != sourceTab && thirdTab != duplicateTab,
                "third tab was not added independently");
            std::filesystem::copy_file(duplicatePath, thirdPath,
                std::filesystem::copy_options::overwrite_existing);
            SaveDepthWorkflowTestAccess::doc(*app).markSaved(thirdPath);
            phase = 64;
            require(SaveDepthWorkflowTestAccess::detailed(*app), "third tab's initial TIFF save failed");
            require(!SaveDepthWorkflowTestAccess::doc(*app).dirty() &&
                !SaveDepthWorkflowTestAccess::outputKey(*app, thirdTab).empty(),
                "third tab did not record its own successful output condition");
            decoded = io.load(thirdPath);
            require(decoded.buffer.depth == 8 && decoded.hasAlpha,
                "third tab's initial save did not produce 8-bit RGBA");
            SaveDepthWorkflowTestAccess::doc(*app).transform(Transform::FlipV);
            const auto thirdBeforeExit = bytes(thirdPath);
            SaveDepthWorkflowTestAccess::select(*app, sourceTab);
            SaveDepthWorkflowTestAccess::doc(*app).transform(Transform::FlipV);
            const auto sourceBeforeExit = bytes(input);

            phase = 56;
            SendMessageW(frame, WM_CLOSE, 0, 0);
            require(IsWindow(frame) && SaveDepthWorkflowTestAccess::tabCount(*app) == 3 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == input &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty() &&
                bytes(input) == sourceBeforeExit && bytes(duplicatePath) == duplicateBeforeExit &&
                bytes(thirdPath) == thirdBeforeExit,
                "canceling application exit changed the open tabs or their files");

            phase = 58;
            SendMessageW(frame, WM_CLOSE, 0, 0);
            require(IsWindow(frame) && SaveDepthWorkflowTestAccess::tabCount(*app) == 1 &&
                SaveDepthWorkflowTestAccess::activeDocument(*app) &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == thirdPath &&
                SaveDepthWorkflowTestAccess::doc(*app).dirty() && exitPromptCount == 4 &&
                bytes(input) == sourceBeforeExit && bytes(duplicatePath) != duplicateBeforeExit &&
                bytes(thirdPath) == thirdBeforeExit,
                "discard/save/cancel exit sequence did not preserve the remaining dirty tab");

            phase = 70;
            SendMessageW(frame, WM_CLOSE, 0, 0);
            require(!IsWindow(frame) && SaveDepthWorkflowTestAccess::tabCount(*app) == 0 &&
                !SaveDepthWorkflowTestAccess::activeDocument(*app) && exitPromptCount == 5,
                "application exit did not close the remaining tab after retry");
            const auto savedSource = io.load(input);
            const auto savedDuplicate = io.load(duplicatePath);
            const auto savedThird = io.load(thirdPath);
            require(savedSource.buffer.depth == 8 && savedSource.hasAlpha &&
                savedDuplicate.buffer.depth == 8 && savedDuplicate.hasAlpha &&
                savedThird.buffer.depth == 8 && savedThird.hasAlpha &&
                bytes(input) == sourceBeforeExit && bytes(duplicatePath) != duplicateBeforeExit &&
                bytes(thirdPath) != thirdBeforeExit,
                "application exit did not preserve the discarded file and save accepted tabs");

            passed = true;
            KillTimer(nullptr, timer);
            break;
        }
        case 9:
            require(wcscmp(title, L"TIFF保存設定") == 0, "third TIFF settings dialog missing");
            phase = 10;
            closePopupCommand(IDOK);
            break;
        case 10:
            require(wcscmp(title, L"TIFF出力設定") == 0, "third TIFF depth dialog missing");
            chooseEightBit(popup);
            phase = 11;
            closePopupCommand(IDOK);
            break;
        case 11:
            require(wcscmp(title, L"保存時の出力精度") != 0, "same successful output was confirmed twice");
            break;
        case 12:
            require(wcscmp(title, L"TIFF保存設定") == 0, "changed-condition TIFF settings dialog missing");
            phase = 13;
            closePopupCommand(IDOK);
            break;
        case 13:
            require(wcscmp(title, L"TIFF出力設定") == 0, "changed-condition output depth dialog missing");
            chooseSixteenBit(popup);
            phase = 14;
            closePopupCommand(IDOK);
            break;
        case 15:
            require(wcscmp(title, L"TIFF保存設定") == 0, "reduced-depth TIFF settings dialog missing");
            phase = 16;
            closePopupCommand(IDOK);
            break;
        case 16:
            require(wcscmp(title, L"TIFF出力設定") == 0, "reduced-depth output dialog missing");
            chooseEightBit(popup);
            phase = 17;
            closePopupCommand(IDOK);
            break;
        case 17:
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "changed output condition did not request confirmation");
            phase = 18;
            closePopupCommand(IDNO);
            break;
        case 18:
            require(wcscmp(title, L"TIFF保存設定") == 0,
                "declined output condition was incorrectly remembered");
            phase = 19;
            closePopupCommand(IDOK);
            break;
        case 19:
            require(wcscmp(title, L"TIFF出力設定") == 0, "reconfirmed output depth dialog missing");
            chooseEightBit(popup);
            phase = 20;
            closePopupCommand(IDOK);
            break;
        case 20: {
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "declining output condition consumed the confirmation");
            phase = 21;
            closePopupCommand(IDYES);
            break;
        }
        case 21:
            require(wcscmp(title, L"TIFF保存設定") == 0, "same-condition TIFF settings dialog missing");
            phase = 22;
            closePopupCommand(IDOK);
            break;
        case 22:
            require(wcscmp(title, L"TIFF出力設定") == 0, "same-condition output depth dialog missing");
            chooseEightBit(popup);
            phase = 23;
            closePopupCommand(IDOK);
            break;
        case 23:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "same successful output condition was confirmed again");
            break;
        case 24:
            require(wcscmp(title, L"TIFF保存設定") == 0, "close fixture TIFF settings dialog missing");
            phase = 25;
            closePopupCommand(IDOK);
            break;
        case 25:
            require(wcscmp(title, L"TIFF出力設定") == 0, "close fixture output depth dialog missing");
            chooseEightBit(popup, 8);
            phase = 26;
            closePopupCommand(IDOK);
            break;
        case 26:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "8-bit source unexpectedly requested a precision warning");
            break;
        case 27:
            require(wcscmp(title, L"画像の保存確認") == 0, "first close confirmation missing");
            phase = 28;
            closePopupCommand(IDYES);
            break;
        case 28:
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "close-time save did not warn after edit depth changed");
            closeWarningDeclined = true;
            phase = 29;
            closePopupCommand(IDNO);
            break;
        case 30:
            require(wcscmp(title, L"画像の保存確認") == 0, "canceled close confirmation missing");
            phase = 31;
            closePopupCommand(IDCANCEL);
            break;
        case 32:
            require(wcscmp(title, L"画像の保存確認") == 0, "retry close confirmation missing");
            phase = 33;
            closePopupCommand(IDYES);
            break;
        case 33:
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "close-time warning was consumed by the declined attempt");
            closeWarningAccepted = true;
            phase = 34;
            closePopupCommand(IDYES);
            break;
        case 34:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "accepted close-time output condition was confirmed twice");
            break;
        case 36:
            require(wcscmp(title, L"TIFF保存設定") == 0, "duplicate TIFF settings dialog missing");
            phase = 37;
            closePopupCommand(IDOK);
            break;
        case 37:
            require(wcscmp(title, L"TIFF出力設定") == 0, "duplicate output depth dialog missing");
            chooseEightBit(popup);
            phase = 38;
            closePopupCommand(IDOK);
            break;
        case 38:
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "duplicate inherited the source tab's warning suppression");
            duplicatePrecisionWarningShown = true;
            phase = 39;
            closePopupCommand(IDYES);
            break;
        case 40:
            require(wcscmp(title, L"TIFF保存設定") == 0, "source repeat TIFF settings dialog missing");
            phase = 41;
            closePopupCommand(IDOK);
            break;
        case 41:
            require(wcscmp(title, L"TIFF出力設定") == 0, "source repeat output depth dialog missing");
            chooseEightBit(popup);
            phase = 42;
            closePopupCommand(IDOK);
            break;
        case 42:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "source tab lost its own successful confirmation");
            break;
        case 43:
            require(wcscmp(title, L"TIFF保存設定") == 0, "duplicate repeat TIFF settings dialog missing");
            phase = 44;
            closePopupCommand(IDOK);
            break;
        case 44:
            require(wcscmp(title, L"TIFF出力設定") == 0, "duplicate repeat output depth dialog missing");
            chooseEightBit(popup);
            phase = 45;
            closePopupCommand(IDOK);
            break;
        case 45:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "duplicate tab lost its own successful confirmation");
            break;
        case 46:
            require(wcscmp(title, L"TIFF保存設定") == 0,
                "source full-precision TIFF settings dialog missing");
            phase = 47;
            closePopupCommand(IDOK);
            break;
        case 47:
            require(wcscmp(title, L"TIFF出力設定") == 0,
                "source full-precision output dialog missing");
            chooseSixteenBit(popup);
            phase = 48;
            closePopupCommand(IDOK);
            break;
        case 48:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "full-precision source save unexpectedly requested a reduction warning");
            break;
        case 49:
            require(wcscmp(title, L"TIFF保存設定") == 0,
                "locked low-precision TIFF settings dialog missing");
            phase = 50;
            closePopupCommand(IDOK);
            break;
        case 50:
            require(wcscmp(title, L"TIFF出力設定") == 0,
                "locked low-precision output dialog missing");
            chooseEightBit(popup);
            phase = 51;
            closePopupCommand(IDOK);
            break;
        case 51:
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "locked low-precision save did not request confirmation");
            saveFailureWarningShown = true;
            phase = 51;
            closePopupCommand(IDYES);
            break;
        case 52:
            require(wcscmp(title, L"TIFF保存設定") == 0,
                "retry TIFF settings dialog missing");
            phase = 53;
            closePopupCommand(IDOK);
            break;
        case 53:
            require(wcscmp(title, L"TIFF出力設定") == 0,
                "retry TIFF output dialog missing");
            chooseEightBit(popup);
            phase = 54;
            closePopupCommand(IDOK);
            break;
        case 54:
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "failed save consumed the output precision confirmation");
            phase = 55;
            closePopupCommand(IDYES);
            break;
        case 55:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "successful retry requested duplicate confirmation");
            break;
        case 56:
            require(wcscmp(title, L"画像の保存確認") == 0,
                "first application-exit save prompt missing");
            ++exitPromptCount;
            phase = 57;
            closePopupCommand(IDCANCEL);
            break;
        case 58:
            require(wcscmp(title, L"画像の保存確認") == 0,
                "application-exit prompt for the first tab missing");
            ++exitPromptCount;
            phase = 59;
            closePopupCommand(IDNO);
            break;
        case 59:
            require(wcscmp(title, L"画像の保存確認") == 0,
                "application-exit prompt for the second tab missing");
            ++exitPromptCount;
            phase = 68;
            closePopupCommand(IDYES);
            break;
        case 64:
            require(wcscmp(title, L"TIFF保存設定") == 0,
                "third tab TIFF settings dialog missing");
            phase = 65;
            closePopupCommand(IDOK);
            break;
        case 65:
            require(wcscmp(title, L"TIFF出力設定") == 0,
                "third tab output depth dialog missing");
            chooseEightBit(popup);
            phase = 66;
            closePopupCommand(IDOK);
            break;
        case 66:
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "third tab's first low-precision save did not request confirmation");
            phase = 67;
            closePopupCommand(IDYES);
            break;
        case 67:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "third tab's successful save repeated its precision warning");
            break;
        case 68:
            require(wcscmp(title, L"画像の保存確認") == 0,
                "third tab's exit prompt missing after earlier tabs were handled");
            ++exitPromptCount;
            phase = 69;
            closePopupCommand(IDCANCEL);
            break;
        case 70:
            require(wcscmp(title, L"画像の保存確認") == 0,
                "remaining tab's exit prompt missing after retry");
            ++exitPromptCount;
            phase = 71;
            closePopupCommand(IDYES);
            break;
        case 71:
            require(wcscmp(title, L"保存時の出力精度") != 0 &&
                wcscmp(title, L"画像の保存確認") != 0,
                "unexpected extra warning while saving the remaining tab");
            break;
        case 80:
            require(wcscmp(title, L"PNG／GIF保存設定") == 0, "PNG settings dialog missing");
            if (!IsWindowEnabled(GetDlgItem(popup, IDOK))) break;
            phase = 81;
            closePopupCommand(IDOK);
            break;
        case 81:
            require(wcscmp(title, L"PNG出力設定") == 0, "PNG output depth dialog missing");
            chooseEightBit(popup);
            phase = 82;
            closePopupCommand(IDOK);
            break;
        case 82:
            require(wcscmp(title, L"保存時の出力精度") == 0, "PNG precision warning missing");
            phase = 83;
            closePopupCommand(IDYES);
            break;
        case 83:
        case 84:
            require(wcscmp(title, L"保存時の出力精度") != 0,
                "normal PNG save repeated its precision warning");
            break;
        case 85:
        case 87:
            require(wcscmp(title, L"保存時の出力精度") == 0, "JPEG precision warning missing");
            {
                wchar_t body[1024]{};
                GetDlgItemTextW(popup, 0xffff, body, 1024);
                require(wcsstr(body, L"JPEG") && wcsstr(body, L"16bit") &&
                    wcsstr(body, L"8bit") && wcsstr(body, L"背景色"), "JPEG precision warning details missing");
            }
            ++jpegWarnings;
            phase = phase == 85 ? 86 : 88;
            closePopupCommand(IDYES);
            break;
        case 86:
        case 88:
        case 89: {
            require(wcscmp(title, L"保存時の出力精度") != 0 && popup && popup != frame,
                "unexpected JPEG warning or missing preview");
            auto* state = reinterpret_cast<JpegDialogState*>(GetWindowLongPtrW(popup, DWLP_USER));
            require(state != nullptr, "JPEG preview state missing");
            if (!state->decoded || state->ready != state->generation || !IsWindowEnabled(GetDlgItem(popup, IDOK))) break;
            ++jpegPreviews;
            jpegPreviewBytes = previewBytes(state->output->handle());
            const bool cancel = phase == 86;
            phase = 90;
            closePopupCommand(cancel ? IDCANCEL : IDOK);
            break;
        }
        case 90:
            break;
        case 91:
        case 92: {
            require(wcscmp(title, L"保存時の出力精度") == 0, "opaque JPEG precision warning missing");
            wchar_t body[1024]{};
            GetDlgItemTextW(popup, 0xffff, body, 1024);
            require(wcsstr(body, L"JPEG") && wcsstr(body, L"16bit") && wcsstr(body, L"8bit") &&
                !wcsstr(body, L"背景色"), "opaque JPEG warning describes the wrong output");
            const bool accept = phase == 92;
            phase = 94;
            closePopupCommand(accept ? IDYES : IDNO);
            break;
        }
        case 93:
            require(popup == frame, "opaque JPEG normal save unexpectedly opened a dialog");
            break;
        case 94:
            break;
        case 95:
        case 97:
            require(wcscmp(title, L"保存時の出力精度") == 0,
                "JPEG publication failure consumed the precision warning");
            phase = phase == 95 ? 96 : 98;
            closePopupCommand(IDYES);
            break;
        case 96:
        case 98: {
            require(popup && popup != frame && wcscmp(title, L"保存時の出力精度") != 0,
                "JPEG publication preview missing");
            auto* state = reinterpret_cast<JpegDialogState*>(GetWindowLongPtrW(popup, DWLP_USER));
            require(state != nullptr, "JPEG publication preview state missing");
            if (phase == 96 && !failurePreviewChanged) {
                SetDlgItemInt(popup, 101, 37, FALSE);
                failurePreviewChanged = true;
                break;
            }
            if (!state->decoded || state->ready != state->generation || !IsWindowEnabled(GetDlgItem(popup, IDOK))) break;
            if (phase == 96) require(state->options.quality == 37, "JPEG changed preview quality not applied");
            jpegPreviewBytes = previewBytes(state->output->handle());
            phase = 99;
            closePopupCommand(IDOK);
            break;
        }
        case 99:
            break;
        case 100:
        case 101:
        case 103: {
            require(wcscmp(title, L"保存時の出力精度") == 0, "WebP precision warning missing");
            wchar_t body[1024]{};
            GetDlgItemTextW(popup, 0xffff, body, 1024);
            require(wcsstr(body, L"WebP") && wcsstr(body, L"16bit") && wcsstr(body, L"8bit"),
                "WebP precision warning details missing");
            const int oldPhase = phase;
            phase = oldPhase == 100 ? 106 : oldPhase == 101 ? 102 : 104;
            closePopupCommand(oldPhase == 100 ? IDNO : IDYES);
            break;
        }
        case 102:
        case 104:
        case 105:
            require(wcscmp(title, L"保存時の出力精度") != 0, "unexpected repeated WebP warning");
            break;
        case 106:
            break;
        case 110:
        case 111: {
            require(wcscmp(title, L"保存時の出力精度") == 0, "BMP precision warning missing");
            wchar_t body[1024]{};
            GetDlgItemTextW(popup, 0xffff, body, 1024);
            require(wcsstr(body, L"BMP") && wcsstr(body, L"16bit") && wcsstr(body, L"8bit"),
                "BMP precision warning details missing");
            const bool accept = phase == 111;
            phase = 113;
            closePopupCommand(accept ? IDYES : IDNO);
            break;
        }
        case 112:
            require(popup == frame, "BMP repeated normal save unexpectedly opened a dialog");
            break;
        case 113:
            break;
        case 120:
            require(wcscmp(title, L"TIFF保存設定") == 0, "depth history TIFF settings missing");
            phase = 121;
            closePopupCommand(IDOK);
            break;
        case 121:
            require(wcscmp(title, L"TIFF出力設定") == 0, "depth history TIFF output settings missing");
            chooseEightBit(popup);
            phase = 122;
            closePopupCommand(IDOK);
            break;
        case 122:
        case 124:
        case 125: {
            require(wcscmp(title, L"保存時の出力精度") == 0, "depth history precision warning missing");
            const bool accept = phase != 124;
            phase = 127;
            closePopupCommand(accept ? IDYES : IDNO);
            break;
        }
        case 123:
        case 126:
            require(popup == frame, "unexpected warning for depth history save");
            break;
        case 127:
            break;
        case 128:
            break;
        case 130:
            require(wcscmp(title, L"画像の保存確認") == 0, "multi-close first save prompt missing");
            require(SaveDepthWorkflowTestAccess::doc(*app).path() == multiClosePaths[0], "multi-close first target mismatch");
            phase = 131;
            closePopupCommand(IDYES);
            break;
        case 131:
            require(wcscmp(title, L"保存時の出力精度") == 0, "multi-close precision warning missing");
            phase = 132;
            closePopupCommand(IDYES);
            break;
        case 132:
            require(wcscmp(title, L"画像の保存確認") == 0, "multi-close second discard prompt missing");
            require(SaveDepthWorkflowTestAccess::doc(*app).path() == multiClosePaths[1], "multi-close second target mismatch");
            phase = 133;
            closePopupCommand(IDNO);
            break;
        case 133:
            require(wcscmp(title, L"画像の保存確認") == 0, "multi-close third cancel prompt missing");
            require(SaveDepthWorkflowTestAccess::doc(*app).path() == multiClosePaths[2], "multi-close third target mismatch");
            phase = 136;
            closePopupCommand(IDCANCEL);
            break;
        case 134:
        case 135:
            require(wcscmp(title, L"画像の保存確認") == 0, "multi-close cleanup prompt missing");
            phase = 136;
            closePopupCommand(IDNO);
            break;
        case 136:
            break;
        case 140:
            require(wcscmp(title, L"画像の保存確認") == 0 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == multiClosePaths[0], "multi-exit first prompt mismatch");
            phase = 141;
            closePopupCommand(IDNO);
            break;
        case 141:
            require(wcscmp(title, L"画像の保存確認") == 0 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == multiClosePaths[1], "multi-exit second prompt mismatch");
            phase = 142;
            closePopupCommand(IDYES);
            break;
        case 142:
            require(wcscmp(title, L"保存時の出力精度") == 0, "multi-exit precision warning missing");
            phase = 143;
            closePopupCommand(IDYES);
            break;
        case 143:
            require(wcscmp(title, L"画像の保存確認") == 0 &&
                SaveDepthWorkflowTestAccess::doc(*app).path() == multiClosePaths[2], "multi-exit third prompt mismatch");
            phase = 146;
            closePopupCommand(IDCANCEL);
            break;
        case 144:
        case 145:
            require(wcscmp(title, L"画像の保存確認") == 0, "multi-exit cleanup prompt missing");
            phase = 146;
            closePopupCommand(IDNO);
            break;
        case 146:
            break;
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "save-depth phase %d: %s\n", phase, error.what());
        KillTimer(nullptr, timer);
        HWND popup = currentPopup ? currentPopup : (frame ? GetLastActivePopup(frame) : nullptr);
        if (popup && popup != frame) {
            wchar_t title[96]{};
            GetWindowTextW(popup, title, 96);
            DWORD process{};
            GetWindowThreadProcessId(popup, &process);
            if (process == GetCurrentProcessId()) PostMessageW(popup, WM_COMMAND,
                wcscmp(title, L"保存時の出力精度") == 0 ? IDNO : IDCANCEL, 0);
        }
        PostQuitMessage(1);
    }
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2 || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    try {
        folder = argv[1];
        std::filesystem::create_directories(folder);
        input = folder / L"depth-workflow.tif";
        PngImage image{ImageBuffer(8, 6, 16), true, {}};
        image.resolution = ImageResolution{300, 150};
        for (int y = 0; y < image.buffer.height; ++y) for (int x = 0; x < image.buffer.width; ++x)
            for (int c = 0; c < 4; ++c) {
                const auto value = static_cast<std::uint16_t>(c == 3 ? (x < 2 ? 0 : x < 4 ? 32768 : 65535)
                    : ((x * 7919 + y * 1237 + c * 10007) & 65535));
                std::memcpy(image.buffer.row(y) + size_t(x) * 8 + c * 2, &value, 2);
            }
        WicImageIO{}.save(input, image);
        originalFile = bytes(input);
        MainFrame main(folder / L"settings.ini");
        app = &main;
        const auto timer = SetTimer(nullptr, 0, 35, drive);
        require(timer != 0, "timer creation failed");
        main.run(GetModuleHandleW(nullptr), SW_HIDE, input.c_str());
        CoUninitialize();
        return passed ? 0 : 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        CoUninitialize();
        return 1;
    }
}
