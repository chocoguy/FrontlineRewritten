#include "ui/studio/ExportDefs.h"

IStudioScreens* ScreenInfo;
IStudioLibrary* LibraryInfo;

void NullifyScreenAndLibrary() {
    ScreenInfo = NULL;
    LibraryInfo = NULL;
}
