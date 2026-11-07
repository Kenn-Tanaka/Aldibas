# R10b 入力時の総量予算と大画像の測定

2026-11-06、製品0.1。[ADR-0042](../../ADR.md#adr-0042)に入力受付の方式を記録した。[R10a](../input-admission/README.md)の形式ごとの上限に加え、既存文書を保持したまま次の確保が可能かを確認する。

## 受付判定

目安は物理RAMの半分と4 GiBの小さい方。その中に、現在のプロセスPrivate Usage、次の既知の割当て、表示予約min(1 GiB, 目安の1/4)、コーデック等の余裕256 MiBを収める。OSの利用可能物理RAM・コミット可能量にも、追加確保後256 MiBを残す。判定に必要な照会が失敗した場合も中止する。

32 GiB級の測定環境では総量目安4 GiB、表示予約1 GiB、作業予約256 MiBとなる。予算は入力前の見積りとして使う。ドライバー等の共有領域がPrivate UsageとDXGIの両方へ数えられる場合もあり、判定は保守的になる。

| 領域 | 判定・計測方法 |
| --- | --- |
| 原本とUndo | 既存の全タブ・履歴を含むPrivate UsageをOSから照会する。文書別Undo上限も継続し、予算不足で他タブの履歴を削除しない。 |
| CPU作業領域 | 画像原本、複製、WebP符号化入力、クリップボードの所有コピー／PNGストリーム、キャプチャーDIBの既知の割当て前に検査する。 |
| GPU | 入力の時点で最大1 GiBを予約する。測定では可視タイルの寸法から求めたバイト数と、DXGI Local＋NonLocal CurrentUsageを記録する。 |
| OS全体 | GlobalMemoryStatusExの空き物理RAM・コミット可能量を確認する。判定後に他プロセスが確保した場合は通常の確保失敗処理で既存文書を保護する。 |

[MemoryAdmission](../../src/core/MemoryAdmission.cpp)は判定と入力スコープ、[ProcessMemory](../../src/io/ProcessMemory.cpp)はWindowsの照会を担う。ファイル／メモリ復号、貼り付け、新規、複製、可視範囲の複写、キャプチャーでスコープを開始する。ネストは外側の判定を保つ。予算不足のMemoryBudgetExceededを破損データと区別し、PNGの予算不足から8bit DIBへ自動で切り替えることを防ぐ。

## 測定方法

[InputMemoryPerformanceTest](../../src/tests/InputMemoryPerformanceTest.cpp)の18条件をCTestへperformanceラベルで登録した。各条件を独立したプロセスで逐次実行する。寸法は3840×2160、7680×4320、10000×10000、深度は8／16bit。測定環境の容量は[environment.json](environment.json)、正式な結果は[accepted-results.json](accepted-results.json)、全出力は[performance.log](performance.log)。

- documentsは独立した3文書、各文書の256×256矩形のUndo・Redoと、1280×720の全体表示を扱う。入力スコープで2文書を複製し、描画後にGPU使用量を取得する。計測後に待機文書のUndoで元画素を照合する。履歴は合計約1.5／3 MiBで、各タブの履歴上限を満たすまで使った条件は実機評価に残る。
- clipboardは隔離Window StationにPNG・DIBV5・DIBを用意し、PNG16bitを含む貼り付けの全画素を照合する。取得回数が1で、下位のDIBを取得しないことを確認する。
- fallbackは壊れたPNGと正常なDIBV5／DIBを提示し、取得回数2でDIBV5へ移行する。出力8bitを既存のsRGB出力用変換結果と全画素照合する。正常PNGでは原本深度の画素ハッシュを使う。

CPUのPrivate Usage・Working Setは約1ms間隔のサンプリングと操作終了時の値を記録する。短い一時確保を見逃す可能性がある。process_peak_privateはフィクスチャ生成・コピー元データの準備・照合も含むプロセス全寿命のピークであり、操作区間のピークとは計測区間が異なる。貼り付けの測定は復号完了まで、画素照合用の追加バッファは測定後に作る。

クリップボード占有時間は、任意指定のClipboardReadMetricsでOpenClipboard成功後からCloseClipboardまでを直接測る。復号時間は占有時間に含めない。測定画像は透明・半透明を持つ規則的な画素パターンで、PNGの圧縮率は自然写真と異なる。1回の測定値を全素材・全PCの性能基準とは扱わない。

## 結果

| 1億画素の条件 | 操作区間のCPUピーク GB | GPU GB | 操作 ms | 最大クリップボード占有 ms |
| --- | --- | --- | --- | --- |
| 3文書・8bit | 2.085 | .837 | 865.919 | — |
| 3文書・16bit | 3.290 | .837 | 1254.244 | — |
| PNG貼り付け・8bit | 1.516 | 0 | 175.652 | .792 |
| PNG貼り付け・16bit | 2.334 | 0 | 544.352 | 2.162 |
| DIBへ移行・8bit原本 | 1.906 | 0 | 212.454 | 84.913 |
| DIBへ移行・16bit原本 | 2.307 | 0 | 211.894 | 86.906 |

GBは10億バイト。GPU値はDXGIのプロセス使用量で、CPUとの共有・重複を含み得る。8bit編集原本も表示タイルは16bitなので、1億画素では深度にかかわらずタイルだけで800,000,000バイトとなった。4K／8Kを含む18件がすべて合格した（32.79秒）。正常PNGではDIBを複製する領域が不要になり、破損PNGからの移行時も前の入力を解放してから次を取得する。

予算決定前の予備12条件は[baseline-results.json](baseline-results.json)に残す。予備の占有時間はサンプリングで短時間の取得を捉えられなかったため、正式値は直接計測へ変更した。

## 保護動作と検証範囲

[MemoryBudgetTest](../../src/tests/MemoryBudgetTest.cpp)では、プロセス予算の境界、物理RAM半分、空き物理RAM、コミット量、整数上限、入れ子スコープを確認する。予算不足を強制し、新規・複製・貼り付けの拒否、2タブの画素・アルファ・ICC・dpi・保存先・dirty・Undo／Redo保持、失敗後の開き直しを検証する。実際の巨大確保でOSを枯渇させる操作は用いていない。

Release全ターゲットがビルド成功。関連17件が合格（31.98秒）、AVIFとキャプチャーの追加6件も合格（5.30秒）。[回帰ログ](regression.log)・[入力経路の追加確認](entrypoint-regression.log)参照。既存のClipboardTestの型変換、JPEGプレビュー試験の変数隠蔽の警告は残る。

入力予算の実装・自動確認は完了した。実メモリ枯渇、コーデック内部の追加確保、GPU資源不足、8K表示面、異なるGPU／WARP・高DPI、自然写真、大きい履歴を持つ多数タブ、外部アプリとの交換はV03／V05／V06で継続する。表示予約の1 GiBは今回の条件から採用した値で、実機で不足が分かればADRを更新する。

再実行はReleaseビルド後にctest --test-dir BUILD -C Release -R '^input_memory_' -Vを使う。クリップボードを使う条件は隔離Window Stationを作れる権限で実行し、利用者の実クリップボードを変更しない。
