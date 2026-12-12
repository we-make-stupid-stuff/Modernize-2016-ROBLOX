// ================================
// 	ROBLOX ENGINE REWRITE
//
//	main.cpp - RobloxPlayer thin entry: construct PlayerApp, return run() exit code.
//
//	TODOS: script events/lifecycle.
// ================================
#include "app/PlayerApp.h"

int main(int argc, char* argv[]) {
    PlayerApp app(argc, argv);
    return app.run();
}
