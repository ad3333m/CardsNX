# Music Polish — experimental

Shared video/music search in HOME and the overlay; L/R changes filter in overlay keyboard. The existing direct-link feature remains in HOME. One retry on transient range errors, no retries on authorization or TLS verification failures. Streaming seeking is not advertised because the existing AVIO is sequential; downloaded files retain seek. Initial buffering is exposed by the existing IPC enum. No increase to 24 MiB audio cap or heap. Previous beta release and youtube-extended branch preserved. Build and hardware testing required.

Overlay adds repeat/shuffle and loading state. HOME distinguishes buffering while preserving pause-on-launch. Diagnostic timing is logged at stream resolution and first queued PCM (not measured audible latency). Regression tests use a fake catalog to check search routing and deduplication.
