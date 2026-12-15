# Recording the narration

The video is rendered by `render_demo.py` from the captured results. It contains no synthesised voice: record your own
narration and the renderer fits each scene to it.

1. Read the seven sections in `narration.txt` (written next to the rendered video; the same text is in
   `docs/demo-script.md`). About 2:30 at a calm pace.
2. Record one take, and leave a pause of at least one second between sections.
   Or record seven files named `problem`, `build`, `series`, `port`, `flood`, `mmsd` and `close`.
3. Render:

```bash
python3 docs/video/render_demo.py build/demo --audio take.m4a --pr-status prepared
python3 docs/video/render_demo.py build/demo --audio-dir recordings/ --pr-status submitted --pr-url https://github.com/...
```

`--pr-status` changes the pull-request card and the spoken sentence; say the same word in the recording.
The renderer also writes `demo.srt` (sentence timing from the recording) and `timings.txt`.
The total must stay under 3:00; it prints a warning above 2:58.
