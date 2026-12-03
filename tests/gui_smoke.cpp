// Headless GUI smoke test: run with QT_QPA_PLATFORM=offscreen.
#include "main_window.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <cmath>
#include <numbers>
#include <cstdint>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool ok, const char* msg) { if (!ok) { std::cerr << "FAIL: " << msg << '\n'; std::exit(1); } }
void le(QByteArray& b, std::uint32_t v, int n) { for (int i = 0; i < n; ++i) b.append(char((v >> (8 * i)) & 255)); }
QByteArray wav(unsigned rate, unsigned frames, unsigned channels = 1) {
    QByteArray d;
    for (unsigned i = 0; i < frames; ++i)
        for (unsigned channel = 0; channel < channels; ++channel)
            le(d, std::uint16_t(std::int16_t(std::lround(0.5 * 32767 * std::sin(
                2 * std::numbers::pi * 60.0 * (channel + 1) * i / rate)))), 2);
    QByteArray w("RIFF"); le(w, 36 + std::uint32_t(d.size()), 4); w += "WAVEfmt ";
    le(w, 16, 4); le(w, 1, 2); le(w, channels, 2); le(w, rate, 4);
    le(w, rate * 2 * channels, 4); le(w, 2 * channels, 2); le(w, 16, 2);
    w += "data"; le(w, std::uint32_t(d.size()), 4); return w + d;
}

// setBusy enables Cancel synchronously before the worker thread starts. Cancel
// from this real UI lifecycle event so the regression has no timing race.
class CancelWhenEnabled final : public QObject {
public:
    explicit CancelWhenEnabled(MainWindow& window) : window_(window) {}
protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::EnabledChange && static_cast<QWidget*>(object)->isEnabled())
            window_.cancelAnalysis();
        return false;
    }
private:
    MainWindow& window_;
};
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTemporaryDir dir;
    require(dir.isValid(), "temp dir");
    QFile f(dir.filePath("t.wav"));
    require(f.open(QIODevice::WriteOnly), "write wav");
    f.write(wav(4096, 4096 * 4)); f.close();

    MainWindow w;
    w.show();
    QObject::connect(&w, &MainWindow::analysisFinished, &w, [&w] {
        for (auto* thread : w.findChildren<QThread*>())
            require(!thread->isRunning(), "completion is published only after worker shutdown");
    });
    // 1. Successful analysis off the UI thread.
    QSignalSpy done(&w, &MainWindow::analysisFinished);
    w.openFile(f.fileName());
    require(w.analysisRunning(), "analysis starts in background");
    require(done.wait(20000) && done.first().first().toBool(), "analysis completes");
    require(w.tableRowCount() == 7, "findings table populated");
    require(w.report() && w.report()->input_sha256.size() == 64, "report has hash");
    QApplication::processEvents();  // allow the populated summary/table to finish layout
    for (auto* label : w.findChildren<QLabel*>())
        if (label->accessibleName() == QStringLiteral("Summary"))
            require(label->height() >= label->heightForWidth(label->width()), "summary remains fully visible");
    require(!w.grab().isNull(), "window renders");
    auto* waveform = w.findChild<WaveformWidget*>(QStringLiteral("waveformView"));
    auto* spectrogram = w.findChild<SpectrogramWidget*>(QStringLiteral("spectrogramView"));
    auto* tabs = w.findChild<QTabWidget*>(QStringLiteral("analysisViews"));
    auto* table = w.findChild<QTableWidget*>();
    require(waveform && waveform->hasData() && spectrogram && spectrogram->hasData(), "cached display products populated");
    require(tabs && tabs->count() == 3 && table, "spectrum, waveform and spectrogram tabs available");
    require(waveform->accessibleDescription().contains("16384"), "waveform provides a numeric screen-reader summary");
    const QString shots = qEnvironmentVariable("HUMTRACE_GUI_SHOTS");
    if (!shots.isEmpty()) require(QDir().mkpath(shots), "screenshot directory");
    for (int index = 0; index < tabs->count(); ++index) {
        tabs->setCurrentIndex(index);
        QApplication::processEvents();
        require(!tabs->currentWidget()->grab().isNull(), "each view renders");
        if (!shots.isEmpty()) require(w.grab().save(QDir(shots).filePath(QStringLiteral("view-%1.png").arg(index))), "save view image");
    }
    QTest::keyClick(spectrogram, Qt::Key_End);
    require(table->currentRow() == 6, "spectrogram End selects final findings row");
    QTest::keyClick(spectrogram, Qt::Key_Home);
    require(table->currentRow() == 0, "spectrogram Home selects first findings row");
    QTest::keyClick(spectrogram, Qt::Key_Right);
    require(table->currentRow() == 1, "spectrogram arrow navigation selects matching findings row");
    QTest::mouseClick(spectrogram, Qt::LeftButton, Qt::NoModifier, spectrogram->rect().center());
    require(table->currentRow() > 1 && table->currentRow() < 6, "spectrogram click maps actual source time to a frame");
    // 2. Export, and refusal to overwrite the input.
    require(w.exportJson(dir.filePath("r.json")) && QFile::exists(dir.filePath("r.json")), "export");
    require(!w.exportJson(f.fileName()), "export refuses current input");
    // 3. Invalid file reports an error without crashing.
    QFile bad(dir.filePath("bad.wav")); require(bad.open(QIODevice::WriteOnly), "bad"); bad.write("nope"); bad.close();
    QSignalSpy done2(&w, &MainWindow::analysisFinished);
    w.openFile(bad.fileName());
    require(done2.wait(20000) && !done2.first().first().toBool(), "invalid file fails cleanly");
    require(w.statusText().contains("failed"), "error shown");
    require(waveform->hasData() && spectrogram->hasData(), "failed open retains previous valid views");
    require(!w.exportJson(f.fileName()), "failed open must not change the retained report's protected source");
    require(QFile(f.fileName()).size() == wav(4096, 4096 * 4).size(), "input untouched");
    // Replacing a result and switching channels updates both cached products.
    QFile stereo(dir.filePath("stereo.wav")); require(stereo.open(QIODevice::WriteOnly), "write stereo");
    stereo.write(wav(4096, 4096 * 4, 2)); stereo.close();
    QSignalSpy done3(&w, &MainWindow::analysisFinished);
    w.openFile(stereo.fileName());
    require(done3.wait(20000) && done3.first().first().toBool(), "stereo analysis completes");
    require(w.report()->display.size() == 2, "both channels cached independently");
    QComboBox* channels = nullptr;
    for (auto* box : w.findChildren<QComboBox*>())
        if (box->accessibleName() == QStringLiteral("Channel")) channels = box;
    require(channels && channels->count() == 2, "channel selector populated");
    QApplication::processEvents();
    require(channels->width() >= channels->sizeHint().width(), "channel number remains visible");
    channels->setCurrentIndex(1);
    require(waveform->accessibleDescription().contains("Channel 2") &&
            spectrogram->accessibleDescription().contains("Channel 2"), "channel selection updates both views");
    require(waveform->hasData() && spectrogram->hasData() && !w.grab().isNull(), "second-channel views render");
    // Cached display rendering remains available if the source is temporarily unavailable.
    const QString moved = dir.filePath("held.wav");
    require(QFile::rename(stereo.fileName(), moved), "temporarily move source");
    require(!waveform->grab().isNull() && !spectrogram->grab().isNull(), "cached views do not reopen the source");
    require(QFile::rename(moved, stereo.fileName()), "restore source");
    QPushButton* cancel = nullptr;
    for (auto* button : w.findChildren<QPushButton*>())
        if (button->text() == QStringLiteral("&Cancel")) cancel = button;
    require(cancel, "cancel control found");
    CancelWhenEnabled cancelBeforeStart(w);
    cancel->installEventFilter(&cancelBeforeStart);
    QSignalSpy cancelled(&w, &MainWindow::analysisFinished);
    w.openFile(f.fileName());
    require(cancelled.wait(20000) && !cancelled.first().first().toBool(), "cancelled open completes without replacing result");
    cancel->removeEventFilter(&cancelBeforeStart);
    require(QString::fromStdString(w.report()->input_path) == stereo.fileName(), "cancel keeps the loaded report source");
    require(waveform->hasData() && spectrogram->hasData(), "cancel retains cached views");
    require(!w.exportJson(stereo.fileName()), "cancelled open must not change the retained report's protected source");
    require(QFile(stereo.fileName()).size() == wav(4096, 4096 * 4, 2).size(), "cancel leaves retained recording intact");
    std::cout << "GUI smoke test passed.\n";
    return 0;
}
