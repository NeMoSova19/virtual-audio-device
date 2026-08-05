#include <QtCore/QtGlobal>
#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>

int main(int argc, char* argv[])
{
    QApplication application(argc, argv);
    QLabel label(QStringLiteral("Qt 6.10.3 / MSVC v145 compatibility check"));

    return qVersion() == QStringLiteral("6.10.3") ? 0 : 1;
}
