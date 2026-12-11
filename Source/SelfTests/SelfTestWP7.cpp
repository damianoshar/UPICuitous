//==============================================================================
// WP7 (Wave F, 2026-11-21): the user library and the sample extraction.
//
// R8.4: the checks are split by behaviour into the headers below. This file
// stays the one translation unit the Android source list names.
#include "SelfTestWP7Shared.h"
#include "SelfTestWP7Library.h"
#include "SelfTestWP7Analysis.h"
#include "SelfTestWP7Panel.h"
#include "SelfTestWP7Commands.h"
#include "SelfTestWP7Independence.h"
#include "SelfTestWP7Realtime.h"
#include "SelfTestAccess.h"

void upic::runWP7Checks (upic::SelfTest& t)
{
    try
    {
        upic::runWP7LibraryChecks (t);
        upic::runWP7AnalysisChecks (t);
        upic::runWP7PanelChecks (t);
        upic::runWP7CommandsChecks (t);
        upic::runWP7IndependenceChecks (t);
        upic::runWP7RealtimeChecks (t);
    }
    catch (const std::exception& e)
    {
        t.check (false, "wp7: no exception", e.what());
    }
    catch (...)
    {
        t.check (false, "wp7: no exception", "unknown exception");
    }

    SelfTestAccess::clearLibraryRoot ();

    wp7Parent().deleteRecursively();
}
