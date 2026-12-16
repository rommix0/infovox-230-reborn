# Stand-ins for NVDA's modules

Just enough of NVDA 2026.3 for a synthesizer driver to load and speak outside NVDA,
so that `test_driver.py` can test the real driver code with the real engine.
The same files are in both add-ons; edit them in the infovox-230-reborn repository.

`nvwave.py` models NVDA's audio player (`nvdaHelper/local/wasapi.cpp`) closely: its
three states, when a done-callback fires, what `stop` throws away, how `feed` blocks,
and the trimming of silence before speech. It plays faster than real time.
