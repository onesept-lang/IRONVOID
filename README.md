# IRONVOID v0.2.1 — experimental NAM A2 / ASIO

Windows standalone. Select native MiniFuse ASIO or WASAPI in Audio settings. Start at 48 kHz / 128 samples. Load a mono .nam model with Load AMP and a WAV cabinet impulse with Load CAB. Match the device sample rate to the model. Loading mutes audio; reduce output volume before enabling audio again. AMP and CAB bypass are independent. One mono cabinet IR is supported in this build. No profiles or IRs are bundled. Compilation and physical audio tests are required. Download the latest successful v0.2.1 artifact from Actions. JUCE and NAM Core dependencies retain their respective licenses.

CAB accepts mono NAM captures or mono/stereo WAV IR (stereo downmixed). WAV resampling is handled by JUCE. NAM captures must match device rate unless the model supports arbitrary rates. Errors include filename and reason.
