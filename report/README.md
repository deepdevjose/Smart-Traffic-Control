# IOT214TC CW2 report

The English report uses the supplied CW1 report as the layout reference. The PDF has 17 pages of main text, plus the cover, contents and references.

From the repository root, build the PDF with TeX Live and `latexmk`:

```sh
latexmk -pdf -outdir=report/build report/2686162-IOT214TC-CW2.tex
```

The video link is marked pending. When a URL is available, place it inside the braces of `\newcommand{\demovideo}{}` and rebuild.

Recreate the simulated arrival and service table with:

```sh
cc -std=c11 -Wall -Wextra -Werror -Imain main/traffic.c report/traffic_replay.c -o /tmp/stc-report-replay
/tmp/stc-report-replay
```

The checked-in replay CSV records that run. The 414-second hardware snapshot is in `bench_snapshot_414s.json`. Additional physical UVC and priority records, six-window vision measurements and decoder results are in `tests/results/`.
