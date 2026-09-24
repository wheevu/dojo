#include "app_paths.h"
#include "main_window.h"

#include <QApplication>
#include <QFont>
#include <QMessageBox>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName("NeetCode Reviewer");
    app.setStyle("Fusion");

    QFont uiFont;
    uiFont.setFamilies({"Helvetica Neue", "Arial"});
    uiFont.setPointSize(14);
    app.setFont(uiFont);

    const QString repoRoot = Reviewer::AppPaths::findRepoRoot();
    if (repoRoot.isEmpty()) {
        QMessageBox::critical(nullptr,
                              "NeetCode Reviewer",
                              "Could not locate the repo root. Run the app from inside the NeetCode repo or its build directory.");
        return 1;
    }

    Reviewer::MainWindow window(repoRoot);
    window.show();
    return app.exec();
}
