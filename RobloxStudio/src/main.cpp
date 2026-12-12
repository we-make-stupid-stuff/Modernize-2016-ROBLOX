// ================================
// 	ROBLOX ENGINE REWRITE
//
//	main.cpp - RobloxStudio thin entry: parse args, create app, exec.
//
//	TODOS: panel hosts (explorer/properties/ribbon) as separate files.
// ================================
#include "app/StudioApp.h"

#include <QtGui/QApplication>

#include <cstdio>

int main(int argc, char* argv[]) {
    StudioOptions opts;
    if (!parseStudioOptions(argc, argv, opts)) {
        printStudioUsage(stderr);
        return 2;
    }
    if (opts.help) {
        printStudioUsage(stdout);
        return 0;
    }
    QApplication app(argc, argv);
    StudioApp window(opts);
    if (!window.initialize()) {
        return 1;
    }
    return window.run();
}
