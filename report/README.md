# IOT214TC CW2 report

The English report uses the supplied CW1 report as the layout reference. The PDF has 20 pages of main text, plus the cover, contents and references.

From the repository root, build the PDF with TeX Live and `latexmk`:

```sh
latexmk -pdf -outdir=report/build report/2686162-IOT214TC-CW2.tex
```

The report's Video Link section includes the [demonstration video on XJTLU Box](https://box.xjtlu.edu.cn/smart-link/2e32bec7-39de-4587-b910-b0699b8c6d0b/) and the [Smart Traffic Control source repository on GitHub](https://github.com/deepdevjose/Smart-Traffic-Control).

Recreate the simulated arrival and service table with:

```sh
cc -std=c11 -Wall -Wextra -Werror -Imain main/traffic.c report/traffic_replay.c -o /tmp/stc-report-replay
/tmp/stc-report-replay
```

The checked-in replay CSV records that run. The 414-second hardware snapshot is in `bench_snapshot_414s.json`. Additional physical UVC and priority records, six-window vision measurements and decoder results are in `tests/results/`.

The persistence test is recorded in `analytics_validation.json` with the original CSV and the later export. Compare `analytics_pre_restart_export.csv` with `analytics_restart_export.csv` by event identifier and the original field names. The later export also contains newer bench events and the `signal_covered` field. The report shows the ESP32 dashboard in **Live data** mode and its crossing evidence list. The screenshots come from a later bench session.

The local verification on 13 December 2026 passed the traffic FSM scenarios, ultrasonic passage checks, analytics aggregation checks, and template-based plate fixtures. The analytics test was compiled against the generated ESP-IDF headers:

```sh
cc -std=c11 -Wall -Wextra -Werror -Ibuild/config -I"$IDF_PATH/components/esp_common/include" \
  -Imain main/analytics_model.c tests/analytics_model_test.c -o /tmp/stc-analytics-test
/tmp/stc-analytics-test
```

Use this command to run the snapshot retention and frame-window checks.

```sh
cc -std=c11 -Wall -Wextra -Werror -Imain \
  tests/violation_evidence_policy_test.c \
  -o /tmp/stc-evidence-policy-test

/tmp/stc-evidence-policy-test
```

The [snapshot integration record](../tests/results/violation_evidence_validation.md) gives the event and frame timestamps, HTTP results, and both hashes from the reboot check.
It also describes the UART-based load test. The [raw benchmark results](../tests/results/violation_evidence_benchmark.json) record the six intervals with streaming and plate recognition active.
