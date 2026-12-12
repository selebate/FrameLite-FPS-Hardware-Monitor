# Intel PresentMon 2.3.1

FrameLite also adds an optional session GUID parameter to PMTraceSession::Start in PresentMonTraceSession.hpp and .cpp. This identifies its own live ETW session during crash recovery. Offline playback and provider selection are unchanged.

FrameLite builds the PresentData collection and analysis code from [GameTechDev/PresentMon v2.3.1](https://github.com/GameTechDev/PresentMon/tree/717c5bf14e80a4a06b70cd16415ae8d40a7ce201/PresentData) with the corresponding CommonUtilities hash and type headers. See [LICENSE.txt](./LICENSE.txt). Keep this copyright and license notice when redistributing.

The downloaded sources were checked against the Git blob IDs in commit `717c5bf14e80a4a06b70cd16415ae8d40a7ce201`. Seven ETW headers have a local change to their event descriptor macros. The cast `(Keyword) keyword_` is spelled `(enum Keyword) keyword_` to disambiguate the enum from the static member of the same name under clang-cl. Event IDs and masks are unchanged. In GpuTrace.hpp the include directory spelling has been normalized from "etw" to "ETW" to match the source tree.

The offline tests use the upstream [Gold fixtures](https://github.com/GameTechDev/PresentMon/tree/717c5bf14e80a4a06b70cd16415ae8d40a7ce201/Tests/Gold) numbered 0 and 2, including the v1 CSV reference outputs. The optional tests/gold.ps1 script verifies the individual files by SHA-256. Downloading the data requires explicit -FetchGold. The source and runtime archives omit these trace files. No test traces, CLI or external PresentMon service are needed at runtime.
