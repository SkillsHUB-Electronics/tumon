// The app's light, dark and system looks. With Windows high contrast on, none of this is used: Qt's Windows style
// draws everything in the system's colours.
#pragma once

#include <QColor>
#include <QString>

class QApplication;

namespace tumon::ui {

struct Theme {
    QColor page, card, border, text, muted, hover, field, disabled, waveSoft, waveStrong, accentText;
    bool dark;
};

inline const QColor kAccent(0x15, 0x65, 0xD0);  // white text on it is above 4.5:1

bool HighContrast();

// `choice` is "light", "dark" or "system". Applies colours, style sheet and title bar to the whole application and
// returns the colours in use.
const Theme& ApplyTheme(QApplication& app, const QString& choice);

// The colours last applied.
const Theme& CurrentTheme();

}  // namespace tumon::ui
