#pragma once

#include <QIcon>
#include <QColor>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>

class VectorIcons {
public:
    static QIcon iconVocalis(const QColor &color = QColor("#a855f7"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        auto sx = [renderSize](double x) -> double {
            return (x - 250.0) / 1500.0 * renderSize;
        };
        auto sy = [renderSize](double y) -> double {
            return (y - 320.0) / 1350.0 * renderSize;
        };

        p.setBrush(QBrush(color));
        p.setPen(Qt::NoPen);

        // Path 1 (Left wing shape)
        QPainterPath path1;
        path1.moveTo(sx(609.349), sy(1126.77));
        path1.cubicTo(sx(610.522), sy(1123.55), sx(656.955), sy(1045.45), sx(656.955), sy(1045.45));
        path1.lineTo(sx(466.765), sy(568.949));
        path1.lineTo(sx(276.575), sy(566.327));
        path1.cubicTo(sx(276.575), sy(566.327), sx(608.176), sy(1130.0), sx(609.348), sy(1126.77));
        path1.closeSubpath();
        p.drawPath(path1);

        // Path 2 (Top diagonal needle)
        QPainterPath path2;
        path2.moveTo(sx(608.017), sy(948.544));
        path2.lineTo(sx(608.017), sy(1124.15));
        path2.lineTo(sx(1221.96), sy(350.888));
        path2.lineTo(sx(608.017), sy(948.544));
        path2.closeSubpath();
        p.drawPath(path2);

        // Path 3 (Right arc soundwave)
        QPainterPath path3;
        path3.moveTo(sx(1412.38), sy(698.846));
        path3.cubicTo(sx(1382.8), sy(690.553), sx(1351.25), sy(686.071), sx(1318.5), sy(686.071));
        path3.cubicTo(sx(1150.47), sy(686.071), sx(1014.06), sy(804.034), sx(1014.06), sy(949.33));
        path3.cubicTo(sx(1014.06), sy(1094.63), sx(1150.47), sy(1212.59), sx(1318.5), sy(1212.59));
        path3.cubicTo(sx(1468.7), sy(1212.59), sx(1593.65), sy(1118.32), sx(1618.46), sy(994.535));
        path3.lineTo(sx(1722.69), sy(928.141));
        path3.cubicTo(sx(1723.18), sy(935.151), sx(1723.43), sy(942.216), sx(1723.43), sy(949.33));
        path3.cubicTo(sx(1723.43), sy(1142.58), sx(1541.98), sy(1299.48), sx(1318.5), sy(1299.48));
        path3.cubicTo(sx(1095.02), sy(1299.48), sx(913.574), sy(1142.58), sx(913.574), sy(949.33));
        path3.cubicTo(sx(913.574), sy(756.077), sx(1095.02), sy(599.18), sx(1318.5), sy(599.18));
        path3.cubicTo(sx(1387.76), sy(599.18), sx(1452.98), sy(614.247), sx(1510.01), sy(640.795));
        path3.lineTo(sx(1412.38), sy(698.846));
        path3.closeSubpath();
        p.drawPath(path3);

        // Path 4 (Bottom diagonal accent)
        QPainterPath path4;
        path4.moveTo(sx(1318.5), sy(949.331));
        path4.lineTo(sx(1127.16), sy(985.745));
        path4.lineTo(sx(608.017), sy(1649.11));
        path4.lineTo(sx(1318.5), sy(949.331));
        path4.closeSubpath();
        p.drawPath(path4);

        pixmap.setDevicePixelRatio(size < 32 ? 2.0 : 1.0);
        return QIcon(pixmap);
    }
    static QIcon iconMic(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        QPen pen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(QBrush(color));

        // Mic capsule
        p.drawRoundedRect(QRectF(size * 0.35, size * 0.15, size * 0.30, size * 0.45), size * 0.15, size * 0.15);

        // Mic arc
        p.setBrush(Qt::NoBrush);
        QRectF arcRect(size * 0.22, size * 0.25, size * 0.56, size * 0.42);
        p.drawArc(arcRect, 0, -180 * 16);

        // Stand base
        p.drawLine(QPointF(size * 0.5, size * 0.67), QPointF(size * 0.5, size * 0.84));
        p.drawLine(QPointF(size * 0.32, size * 0.84), QPointF(size * 0.68, size * 0.84));

        return QIcon(pixmap);
    }

    static QIcon iconMicWaves(const QColor &color = QColor("#4ade80"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.8, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(QBrush(color));

        // Center mic capsule
        p.drawRoundedRect(QRectF(s * 0.38, s * 0.16, s * 0.24, s * 0.42), s * 0.12, s * 0.12);

        // Mic arc
        p.setBrush(Qt::NoBrush);
        QRectF arcRect(s * 0.28, s * 0.26, s * 0.44, s * 0.38);
        p.drawArc(arcRect, 0, -180 * 16);

        // Stand base
        p.drawLine(QPointF(s * 0.50, s * 0.64), QPointF(s * 0.50, s * 0.82));
        p.drawLine(QPointF(s * 0.34, s * 0.82), QPointF(s * 0.66, s * 0.82));

        // Radiating speech sound waves on both sides
        QPen wavePen(color, qMax(1.6, s * 0.075), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(wavePen);

        // Left inner wave
        QRectF leftWave1(s * 0.15, s * 0.22, s * 0.24, s * 0.32);
        p.drawArc(leftWave1, 95 * 16, 170 * 16);

        // Left outer wave
        QRectF leftWave2(s * 0.04, s * 0.14, s * 0.32, s * 0.48);
        p.drawArc(leftWave2, 100 * 16, 160 * 16);

        // Right inner wave
        QRectF rightWave1(s * 0.61, s * 0.22, s * 0.24, s * 0.32);
        p.drawArc(rightWave1, -85 * 16, 170 * 16);

        // Right outer wave
        QRectF rightWave2(s * 0.64, s * 0.14, s * 0.32, s * 0.48);
        p.drawArc(rightWave2, -80 * 16, 160 * 16);

        return QIcon(pixmap);
    }

    static QIcon iconMicMuted(const QColor &color = QColor("#d4883b"), int size = 24)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        QPen pen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(QBrush(color));

        // Mic capsule
        p.drawRoundedRect(QRectF(size * 0.35, size * 0.15, size * 0.30, size * 0.45), size * 0.15, size * 0.15);

        // Mic arc
        p.setBrush(Qt::NoBrush);
        QRectF arcRect(size * 0.22, size * 0.25, size * 0.56, size * 0.42);
        p.drawArc(arcRect, 0, -180 * 16);

        // Stand base
        p.drawLine(QPointF(size * 0.5, size * 0.67), QPointF(size * 0.5, size * 0.84));
        p.drawLine(QPointF(size * 0.32, size * 0.84), QPointF(size * 0.68, size * 0.84));

        // Diagonal slash line
        QPen slashPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(slashPen);
        p.drawLine(QPointF(size * 0.20, size * 0.15), QPointF(size * 0.80, size * 0.85));

        return QIcon(pixmap);
    }

    static QIcon iconPause(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QBrush(color));

        p.drawRoundedRect(QRectF(size * 0.24, size * 0.2, size * 0.20, size * 0.6), 2, 2);
        p.drawRoundedRect(QRectF(size * 0.56, size * 0.2, size * 0.20, size * 0.6), 2, 2);

        return QIcon(pixmap);
    }

    static QIcon iconPlay(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QBrush(color));

        QPainterPath path;
        path.moveTo(size * 0.28, size * 0.20);
        path.lineTo(size * 0.80, size * 0.50);
        path.lineTo(size * 0.28, size * 0.80);
        path.closeSubpath();
        p.drawPath(path);

        return QIcon(pixmap);
    }

    static QIcon iconRefresh(const QColor &color = QColor("#e0e0e0"), int size = 24)
    {
        QPixmap pixmap(size * 2, size * 2);
        pixmap.setDevicePixelRatio(2);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(color, size * 0.115, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

        const QRectF bounds(size * 0.18, size * 0.18, size * 0.64, size * 0.64);
        painter.drawArc(bounds, -52 * 16, -281 * 16);

        QPainterPath head;
        head.moveTo(size * 0.58, size * 0.34);
        head.lineTo(size * 0.785, size * 0.355);
        head.lineTo(size * 0.80, size * 0.15);
        painter.drawPath(head);
        return QIcon(pixmap);
    }

    static QIcon iconFolder(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QBrush(QColor(color.red(), color.green(), color.blue(), 40)));

        QPainterPath path;
        path.moveTo(size * 0.15, size * 0.30);
        path.lineTo(size * 0.40, size * 0.30);
        path.lineTo(size * 0.50, size * 0.40);
        path.lineTo(size * 0.85, size * 0.40);
        path.lineTo(size * 0.85, size * 0.78);
        path.lineTo(size * 0.15, size * 0.78);
        path.closeSubpath();
        p.drawPath(path);

        return QIcon(pixmap);
    }

    static QIcon iconClear(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        QPen pen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Angled eraser body
        QPainterPath path;
        path.moveTo(size * 0.35, size * 0.18);
        path.lineTo(size * 0.78, size * 0.61);
        path.lineTo(size * 0.58, size * 0.81);
        path.lineTo(size * 0.15, size * 0.38);
        path.closeSubpath();
        p.drawPath(path);

        // Division line on eraser
        p.drawLine(QPointF(size * 0.45, size * 0.28), QPointF(size * 0.25, size * 0.48));
        // Base sweep underline
        p.drawLine(QPointF(size * 0.48, size * 0.84), QPointF(size * 0.88, size * 0.84));

        return QIcon(pixmap);
    }

    static QIcon iconSettings(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        QPen pen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        p.drawEllipse(QRectF(size * 0.32, size * 0.32, size * 0.36, size * 0.36));

        for (int i = 0; i < 8; ++i) {
            p.save();
            p.translate(size * 0.5, size * 0.5);
            p.rotate(i * 45);
            p.fillRect(QRectF(-size * 0.07, -size * 0.44, size * 0.14, size * 0.16), QBrush(color));
            p.restore();
        }

        return QIcon(pixmap);
    }

    static QPixmap statusDot(const QColor &color, int size = 16)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal center = size / 2.0;
        qreal coreRadius = (size * 0.25);
        qreal haloRadius = (size * 0.40);

        // Soft outer halo with safety margin
        QColor halo = color;
        halo.setAlpha(50);
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(QPointF(center, center), haloRadius, haloRadius);

        // Core solid circle
        p.setBrush(color);
        p.drawEllipse(QPointF(center, center), coreRadius, coreRadius);

        return pixmap;
    }

    static QIcon iconEye(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Eye shape
        QPainterPath eyePath;
        eyePath.moveTo(s * 0.15, s * 0.50);
        eyePath.cubicTo(s * 0.32, s * 0.22, s * 0.68, s * 0.22, s * 0.85, s * 0.50);
        eyePath.cubicTo(s * 0.68, s * 0.78, s * 0.32, s * 0.78, s * 0.15, s * 0.50);
        p.drawPath(eyePath);

        // Pupil
        p.setPen(Qt::NoPen);
        p.setBrush(QBrush(color));
        p.drawEllipse(QPointF(s * 0.50, s * 0.50), s * 0.14, s * 0.14);

        return QIcon(pixmap);
    }

    static QIcon iconEyeOff(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Eye shape
        QPainterPath eyePath;
        eyePath.moveTo(s * 0.15, s * 0.50);
        eyePath.cubicTo(s * 0.32, s * 0.22, s * 0.68, s * 0.22, s * 0.85, s * 0.50);
        eyePath.cubicTo(s * 0.68, s * 0.78, s * 0.32, s * 0.78, s * 0.15, s * 0.50);
        p.drawPath(eyePath);

        // Small Pupil outline
        p.drawEllipse(QPointF(s * 0.50, s * 0.50), s * 0.12, s * 0.12);

        // Diagonal slash line
        QPen slashPen(color, qMax(1.8, s * 0.09), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(slashPen);
        p.drawLine(QPointF(s * 0.20, s * 0.22), QPointF(s * 0.80, s * 0.78));

        return QIcon(pixmap);
    }

    static QIcon iconCheck(const QColor &color = QColor("#4CAF50"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(2.0, s * 0.12), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        QPainterPath path;
        path.moveTo(s * 0.22, s * 0.52);
        path.lineTo(s * 0.42, s * 0.72);
        path.lineTo(s * 0.78, s * 0.28);
        p.drawPath(path);

        return QIcon(pixmap);
    }

    static QIcon iconDownload(const QColor &color = QColor("#5B9BD5"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.8, s * 0.09), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Arrow shaft
        p.drawLine(QPointF(s * 0.50, s * 0.18), QPointF(s * 0.50, s * 0.58));
        // Arrow head
        QPainterPath head;
        head.moveTo(s * 0.30, s * 0.42);
        head.lineTo(s * 0.50, s * 0.62);
        head.lineTo(s * 0.70, s * 0.42);
        p.drawPath(head);
        // Base tray
        QPainterPath tray;
        tray.moveTo(s * 0.22, s * 0.70);
        tray.lineTo(s * 0.22, s * 0.82);
        tray.lineTo(s * 0.78, s * 0.82);
        tray.lineTo(s * 0.78, s * 0.70);
        p.drawPath(tray);

        return QIcon(pixmap);
    }

    static QIcon iconTrash(const QColor &color = QColor("#E06C75"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Lid handle
        p.drawLine(QPointF(s * 0.40, s * 0.18), QPointF(s * 0.60, s * 0.18));
        // Lid bar
        p.drawLine(QPointF(s * 0.20, s * 0.28), QPointF(s * 0.80, s * 0.28));
        // Bin body
        QPainterPath body;
        body.moveTo(s * 0.28, s * 0.32);
        body.lineTo(s * 0.32, s * 0.82);
        body.lineTo(s * 0.68, s * 0.82);
        body.lineTo(s * 0.72, s * 0.32);
        p.drawPath(body);
        // Vertical ribs inside bin
        p.drawLine(QPointF(s * 0.42, s * 0.42), QPointF(s * 0.42, s * 0.72));
        p.drawLine(QPointF(s * 0.58, s * 0.42), QPointF(s * 0.58, s * 0.72));

        return QIcon(pixmap);
    }

    static QIcon iconConnect(const QColor &color = QColor("#4CAF50"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.8, s * 0.09), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Plug prongs
        p.drawLine(QPointF(s * 0.35, s * 0.15), QPointF(s * 0.35, s * 0.32));
        p.drawLine(QPointF(s * 0.65, s * 0.15), QPointF(s * 0.65, s * 0.32));

        // Plug body
        p.drawRoundedRect(QRectF(s * 0.22, s * 0.32, s * 0.56, s * 0.35), 2, 2);

        // Cord
        p.drawLine(QPointF(s * 0.50, s * 0.67), QPointF(s * 0.50, s * 0.85));

        return QIcon(pixmap);
    }

    static QIcon iconDisconnect(const QColor &color = QColor("#E06C75"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.8, s * 0.09), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Disconnected socket body
        p.drawRoundedRect(QRectF(s * 0.25, s * 0.25, s * 0.50, s * 0.50), 3, 3);

        // Diagonal disconnect slash
        QPen slashPen(color, qMax(2.0, s * 0.10), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(slashPen);
        p.drawLine(QPointF(s * 0.18, s * 0.18), QPointF(s * 0.82, s * 0.82));

        return QIcon(pixmap);
    }

    static QIcon iconTwitch(const QColor &color = QColor("#9146FF"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        p.setPen(Qt::NoPen);
        p.setBrush(QBrush(color));

        // Twitch speech bubble shape
        QPainterPath path;
        path.moveTo(s * 0.15, s * 0.15);
        path.lineTo(s * 0.85, s * 0.15);
        path.lineTo(s * 0.85, s * 0.65);
        path.lineTo(s * 0.65, s * 0.65);
        path.lineTo(s * 0.50, s * 0.82);
        path.lineTo(s * 0.50, s * 0.65);
        path.lineTo(s * 0.15, s * 0.65);
        path.closeSubpath();
        p.drawPath(path);

        // Slit eyes
        p.setBrush(QBrush(QColor("#121215")));
        p.drawRect(QRectF(s * 0.40, s * 0.30, s * 0.08, s * 0.18));
        p.drawRect(QRectF(s * 0.58, s * 0.30, s * 0.08, s * 0.18));

        return QIcon(pixmap);
    }

    static QIcon iconTranslate(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Speech bubble 1 (left/top)
        QPainterPath bubble1;
        bubble1.moveTo(s * 0.15, s * 0.20);
        bubble1.lineTo(s * 0.65, s * 0.20);
        bubble1.cubicTo(s * 0.70, s * 0.20, s * 0.70, s * 0.55, s * 0.65, s * 0.55);
        bubble1.lineTo(s * 0.40, s * 0.55);
        bubble1.lineTo(s * 0.25, s * 0.70);
        bubble1.lineTo(s * 0.25, s * 0.55);
        bubble1.lineTo(s * 0.15, s * 0.55);
        bubble1.cubicTo(s * 0.10, s * 0.55, s * 0.10, s * 0.20, s * 0.15, s * 0.20);
        bubble1.closeSubpath();
        p.drawPath(bubble1);

        // 'A' letter inside bubble 1
        p.drawLine(QPointF(s * 0.32, s * 0.46), QPointF(s * 0.40, s * 0.28));
        p.drawLine(QPointF(s * 0.40, s * 0.28), QPointF(s * 0.48, s * 0.46));
        p.drawLine(QPointF(s * 0.35, s * 0.40), QPointF(s * 0.45, s * 0.40));

        // Speech bubble 2 (right/bottom)
        QPainterPath bubble2;
        bubble2.moveTo(s * 0.50, s * 0.45);
        bubble2.lineTo(s * 0.85, s * 0.45);
        bubble2.cubicTo(s * 0.90, s * 0.45, s * 0.90, s * 0.78, s * 0.85, s * 0.78);
        bubble2.lineTo(s * 0.75, s * 0.78);
        bubble2.lineTo(s * 0.75, s * 0.90);
        bubble2.lineTo(s * 0.62, s * 0.78);
        bubble2.lineTo(s * 0.50, s * 0.78);
        bubble2.cubicTo(s * 0.45, s * 0.78, s * 0.45, s * 0.45, s * 0.50, s * 0.45);
        bubble2.closeSubpath();
        p.drawPath(bubble2);

        // Lines inside bubble 2
        p.drawLine(QPointF(s * 0.58, s * 0.58), QPointF(s * 0.77, s * 0.58));
        p.drawLine(QPointF(s * 0.58, s * 0.67), QPointF(s * 0.72, s * 0.67));

        return QIcon(pixmap);
    }

    static QIcon iconCaptions(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Screen frame
        p.drawRoundedRect(QRectF(s * 0.12, s * 0.20, s * 0.76, s * 0.60), 3, 3);

        // Subtitle line bars
        p.fillRect(QRectF(s * 0.24, s * 0.52, s * 0.32, s * 0.08), QBrush(color));
        p.fillRect(QRectF(s * 0.60, s * 0.52, s * 0.16, s * 0.08), QBrush(color));
        p.fillRect(QRectF(s * 0.24, s * 0.65, s * 0.52, s * 0.08), QBrush(color));

        return QIcon(pixmap);
    }

    static QIcon iconEngine(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Chip / Processor square
        p.drawRoundedRect(QRectF(s * 0.26, s * 0.26, s * 0.48, s * 0.48), 3, 3);
        // Inner core
        p.fillRect(QRectF(s * 0.38, s * 0.38, s * 0.24, s * 0.24), QBrush(color));

        // Pins (top & bottom)
        for (int i = 0; i < 3; ++i) {
            qreal x = s * (0.35 + i * 0.15);
            p.drawLine(QPointF(x, s * 0.14), QPointF(x, s * 0.26));
            p.drawLine(QPointF(x, s * 0.74), QPointF(x, s * 0.86));
        }
        // Pins (left & right)
        for (int i = 0; i < 3; ++i) {
            qreal y = s * (0.35 + i * 0.15);
            p.drawLine(QPointF(s * 0.14, y), QPointF(s * 0.26, y));
            p.drawLine(QPointF(s * 0.74, y), QPointF(s * 0.86, y));
        }

        return QIcon(pixmap);
    }

    static QIcon iconGear(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        qreal cx = s * 0.50;
        qreal cy = s * 0.50;
        qreal rInner = s * 0.16;

        // Inner hole
        p.drawEllipse(QPointF(cx, cy), rInner, rInner);

        // Gear outline
        QPainterPath path;
        const int teeth = 8;
        const double step = (2.0 * 3.141592653589793) / teeth;
        const qreal r1 = s * 0.28;
        const qreal r2 = s * 0.40;

        for (int i = 0; i < teeth; ++i) {
            double a = i * step;
            qreal x1 = cx + r1 * std::cos(a);
            qreal y1 = cy + r1 * std::sin(a);
            qreal x2 = cx + r2 * std::cos(a + step * 0.25);
            qreal y2 = cy + r2 * std::sin(a + step * 0.25);
            qreal x3 = cx + r2 * std::cos(a + step * 0.50);
            qreal y3 = cy + r2 * std::sin(a + step * 0.50);
            qreal x4 = cx + r1 * std::cos(a + step * 0.75);
            qreal y4 = cy + r1 * std::sin(a + step * 0.75);

            if (i == 0) path.moveTo(x1, y1);
            else path.lineTo(x1, y1);
            path.lineTo(x2, y2);
            path.lineTo(x3, y3);
            path.lineTo(x4, y4);
        }
        path.closeSubpath();
        p.drawPath(path);

        return QIcon(pixmap);
    }

    static QIcon iconDashboard(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        const qreal radius = s * 0.05;
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.16, s * 0.30, s * 0.30), radius, radius);
        p.drawRoundedRect(QRectF(s * 0.54, s * 0.16, s * 0.30, s * 0.48), radius, radius);
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.54, s * 0.30, s * 0.30), radius, radius);
        p.drawRoundedRect(QRectF(s * 0.54, s * 0.72, s * 0.30, s * 0.12), radius, radius);

        return QIcon(pixmap);
    }

    static QIcon iconLogout(const QColor &color = QColor("#cccccc"), int size = 24)
    {
        int renderSize = size < 32 ? size * 2 : size;
        QPixmap pixmap(renderSize, renderSize);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = renderSize;
        QPen pen(color, qMax(1.6, s * 0.08), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Open door frame
        p.drawLine(QPointF(s * 0.18, s * 0.16), QPointF(s * 0.56, s * 0.16));
        p.drawLine(QPointF(s * 0.18, s * 0.16), QPointF(s * 0.18, s * 0.84));
        p.drawLine(QPointF(s * 0.18, s * 0.84), QPointF(s * 0.56, s * 0.84));

        // Arrow leaving the door
        p.drawLine(QPointF(s * 0.36, s * 0.50), QPointF(s * 0.84, s * 0.50));
        QPainterPath arrow;
        arrow.moveTo(s * 0.68, s * 0.34);
        arrow.lineTo(s * 0.84, s * 0.50);
        arrow.lineTo(s * 0.68, s * 0.66);
        p.drawPath(arrow);

        return QIcon(pixmap);
    }
};
