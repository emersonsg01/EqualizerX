#include "app_controller.hpp"

#include <QApplication>
#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QLinearGradient>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <array>
#include <cmath>

namespace {

AppController* g_instance = nullptr;

// Same projection as TesseractView.qml: rotate a 4D hypercube in the XW and YZ
// planes, project 4D -> 3D -> 2D and draw its 32 edges.
QPixmap renderTesseract(int size) {
    // App icon artwork (resources/icons/make_icon.py, Dusty Blue Suede palette);
    // the drawn tesseract below is only a fallback.
    static const QPixmap art(QStringLiteral(":/qt/qml/EqualizerX/icons/tesseract_equalizer_256.png"));
    if (!art.isNull())
        return art.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);

    const qreal r = size * 0.22;
    QPainterPath background;
    background.addRoundedRect(QRectF(0, 0, size, size), r, r);
    QLinearGradient bg(0, 0, size, size);
    bg.setColorAt(0, QColor("#111827"));
    bg.setColorAt(1, QColor("#05070c"));
    p.fillPath(background, bg);

    constexpr double a = 0.55, b = 0.35;
    std::array<QPointF, 16> pts;
    std::array<double, 16> depth{};
    for (int i = 0; i < 16; ++i) {
        const double x = (i & 1) ? 1 : -1, y = (i & 2) ? 1 : -1, z = (i & 4) ? 1 : -1,
                     w = (i & 8) ? 1 : -1;
        const double x1 = x * std::cos(a) - w * std::sin(a);
        const double w1 = x * std::sin(a) + w * std::cos(a);
        const double y1 = y * std::cos(b) - z * std::sin(b);
        const double z1 = y * std::sin(b) + z * std::cos(b);
        const double f4 = 2.4 / (3.2 - w1);
        const double f3 = 3.0 / (4.5 - z1 * f4);
        const double s = size * 0.2;
        pts[i] = QPointF(size / 2.0 + x1 * f4 * f3 * s, size / 2.0 + y1 * f4 * f3 * s);
        depth[i] = (w1 + 1.5) / 3.0;
    }

    const QColor cyan("#22d3ee"), violet("#8b5cf6");
    const qreal pen = std::max(1.0, size / 28.0);
    for (int i = 0; i < 16; ++i) {
        for (int bit = 0; bit < 4; ++bit) {
            const int j = i ^ (1 << bit);
            if (j < i)
                continue;
            const double t = std::clamp((depth[i] + depth[j]) / 2.0, 0.0, 1.0);
            QColor c = QColor::fromRgbF(cyan.redF() * (1 - t) + violet.redF() * t,
                                        cyan.greenF() * (1 - t) + violet.greenF() * t,
                                        cyan.blueF() * (1 - t) + violet.blueF() * t);
            p.setPen(QPen(c, pen, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(pts[i], pts[j]);
        }
    }
    return pixmap;
}

} // namespace

AppController::AppController(QObject* parent) : QObject(parent) {
    g_instance = this;
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    tray_ = std::make_unique<QSystemTrayIcon>(tesseractIcon());
    tray_->setToolTip(QStringLiteral("Tesseract Equalizer — Tesseract Studio"));

    auto* menu = new QMenu();
    menu->addAction(tr("Abrir o Tesseract Equalizer"), this, &AppController::showRequested);
    menu->addAction(tr("Janela flutuante"), this, &AppController::miniRequested);
    menu->addSeparator();
    menu->addAction(tr("Fechar interface (o áudio continua)"), this,
                    [this] { emit quitRequested(false); });
    menu->addAction(tr("Encerrar serviço e sair"), this, [this] { emit quitRequested(true); });
    tray_->setContextMenu(menu);

    connect(tray_.get(), &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                    emit showRequested();
            });
    tray_->show();
}

AppController::~AppController() {
    if (tray_)
        delete tray_->contextMenu();
    g_instance = nullptr;
}

AppController* AppController::instance() { return g_instance; }

AppController* AppController::create(QQmlEngine*, QJSEngine*) {
    QJSEngine::setObjectOwnership(g_instance, QJSEngine::CppOwnership);
    return g_instance;
}

bool AppController::trayAvailable() const { return tray_ != nullptr; }

QIcon AppController::tesseractIcon() {
    QIcon icon;
    for (int size : {16, 24, 32, 48, 64, 128, 256})
        icon.addPixmap(renderTesseract(size));
    return icon;
}

bool AppController::writeIcoFile(const QString& path) {
    // Classic layout for maximum compatibility: 32-bit DIB entries up to 128 px
    // (what GDI and old shell APIs expect), PNG only for the 256 px entry.
    const QList<int> sizes = {16, 24, 32, 48, 64, 128, 256};
    QList<QByteArray> images;
    for (int size : sizes) {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        const QImage image =
            renderTesseract(size).toImage().convertToFormat(QImage::Format_ARGB32);
        if (size >= 256) {
            image.save(&buffer, "PNG");
        } else {
            QDataStream dib(&buffer);
            dib.setByteOrder(QDataStream::LittleEndian);
            // BITMAPINFOHEADER; height counts XOR + AND masks
            dib << quint32(40) << qint32(size) << qint32(size * 2) << quint16(1) << quint16(32)
                << quint32(0) << quint32(0) << qint32(0) << qint32(0) << quint32(0) << quint32(0);
            for (int y = size - 1; y >= 0; --y) { // bottom-up BGRA rows
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                for (int x = 0; x < size; ++x)
                    dib << quint8(qBlue(row[x])) << quint8(qGreen(row[x])) << quint8(qRed(row[x]))
                        << quint8(qAlpha(row[x]));
            }
            const int maskStride = ((size + 31) / 32) * 4; // AND mask: all zero (alpha rules)
            for (int i = 0; i < maskStride * size; ++i)
                dib << quint8(0);
        }
        images.append(data);
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out << quint16(0) << quint16(1) << quint16(sizes.size()); // ICONDIR
    quint32 offset = 6 + 16 * sizes.size();
    for (int i = 0; i < sizes.size(); ++i) { // ICONDIRENTRY
        const quint8 dim = sizes[i] >= 256 ? 0 : quint8(sizes[i]);
        out << dim << dim << quint8(0) << quint8(0) << quint16(1) << quint16(32)
            << quint32(images[i].size()) << offset;
        offset += quint32(images[i].size());
    }
    for (const QByteArray& png : images)
        out.writeRawData(png.constData(), static_cast<int>(png.size()));
    return out.status() == QDataStream::Ok;
}

void AppController::notify(const QString& title, const QString& message) {
    if (tray_)
        tray_->showMessage(title, message, tesseractIcon(), 3000);
}
