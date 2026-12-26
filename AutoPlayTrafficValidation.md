# レース中の接触回避

プレイヤーとライバルは共通の走行ライン、目標速度100%を使用する。加速中に車間が広がることは許容する。前車への接近時は車体寸法、相対速度、停止距離から一時的な速度上限を求め、必要な場合に前車の制動要求を伝える。停止した前車には低速で接近できる。

## 検証方法

筑波、Release x64、物理600 Hz、ABS・TCS・ESC全ONで、3台とも自動運転して検証する。接触は衝突解決前に各物理ステップで検出し、同一ペアの同一ステップは1回として集計する。`min_clearance` は車体の分離軸に沿った最大間隔で、正の値は非接触を示す。中心間距離が20m未満のときに測定する。

| 検証 | 時間 | 接触回数 | 最小分離間隔 |
| --- | ---: | ---: | ---: |
| 通常走行 | 160秒 | 0 | 0.309m |
| 急停止 | 45秒 | 0 | 0.309m |
| 高速域からの急停止 | 65秒 | 0 | 0.176m |
| 再合流 | 45秒 | 0 | 0.293m |

`--traffic-test normal` は通常走行、`brake-check` は12〜18秒、`late-brake-check` は45〜51秒にライバル1を停止させる。`rejoin` は20秒に走行中のプレイヤーの後方へライバルを配置する。通常走行では検証用オプションを省略できる。

Release x64をビルド後、未使用の出力名で再検証できる。

```powershell
Start-Process -FilePath .\.codex-debug\KurumaSimulator.exe -ArgumentList '--telemetry','.codex-debug\traffic-recheck.csv','--seconds','65','--hz','20','--physics-hz','600','--transmission','mt','--assists','all','--rivals','on','--traffic-test','late-brake-check' -WindowStyle Hidden -Wait
```

車両ごとの速度、速度上限、累積接触回数、最小分離間隔は、出力名に `.traffic.csv` を付けたファイルに記録される。手動運転のプレイヤーによる接触までは防止できない。
