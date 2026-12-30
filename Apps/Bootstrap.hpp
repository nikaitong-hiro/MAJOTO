#pragma once
namespace ge::app {
enum class Mode { editor, game };
int launch(Mode mode, int argc, char** argv);
}
