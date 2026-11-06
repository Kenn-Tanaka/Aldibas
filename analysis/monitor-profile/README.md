# P02a モニターICCの表示専用変換

2026-11-06。製品バージョンは0.1。P02を段階実装し、今回はモニターICCの選択、画面専用変換、移動・設定通知・再アクティブ化への追従を追加した。高精度の中間面・最終量子化とディザリング、通知のない背景ICC割当て変更の監視はP02bに残す。

## 実装

- 表示先HWNDのモニターを`MonitorFromWindow`で選ぶ。表示DCへ`GetICMProfileW`を問い合わせ、現在のRGB ICCを読む。Windowsの割当て・校正・ガンマランプを変更するAPIは呼ばない。
- モニターICCは16MiBまで。ヘッダーの長さ・RGB・シグネチャに加え、WICで1画素を実変換する。欠損、不正、非RGB、未対応はsRGBへ戻す。元画像の入力ICCエラーを隠す方式にはしていない。
- IOインスタンスに最大16モニターの不変スナップショットを保持する。移動時は子プレビューも再描画する。表示／設定／システム色通知と再アクティブ化で再取得し、ICCバイト列が変化した場合だけCanvas・3点切り抜きの画像キャッシュを更新する。
- `screenTile`へHWNDと手動ガンマを明示する。入力ICC→モニターICC（利用不可時sRGB）→8bit非乗算BGRA→手動表示ガンマ→必要ならアルファ乗算。Canvas・JPEG・合成・描画色・3点切り抜きの画像表示へ接続する。
- 出力処理用の`displayTile`は従来のsRGB変換を維持する。保存、DIBコピー、壁紙、スポイト、F2／F3、原本画素・ICC・深度・透過・dpi・履歴・選択・Viewに表示先を混入させない。追加の設定UI・設定ファイル項目・外部依存はない。

## 判定条件と専用試験

[monitor_profiles.py](../../src/tests/monitor_profiles.py)が独立した合成ICC／PNGを一時フォルダーへ生成する。実モニターのICC割当てやレジストリは変更しない。

| 対象 | 条件・判定 |
| --- | --- |
| 独立した色比較24条件 | 8／16bit × 透過有無 × 入力ICCなし／線形／ガンマ2.2 × 手動ガンマ無効／有効。出力先はガンマ1.8のRGB ICC。Pillow／LittleCMSで入力→出力を別計算し、不透明画素RGBの各成分誤差≤3/255、A=255、入力ファイル不変。 |
| ICCと失敗 | 正常な2種類のRGB ICC、欠損、不正ヘッダー、GRAY、必要なタグの破損、16MiB超過。無効な出力ICCは空データとInvalidProfile状態を返す。 |
| CPU表示 | 8／16bit × 透過有無、1031×7px。同一モニターのキャッシュ再利用・再取得と旧スナップショットの有効性、無指定時の従来sRGBとの厳密一致、ICC→手動ガンマ→乗算の順序。A不変、乗算の丸め誤差≤1。1024px境界の分割と全体をバイト比較。 |
| 原本と出力 | RGB・完全透明画素を含むA・ICC・深度を保持しPNG往復。原本dpiは不変、PNGのpixels/metre丸め後は各軸0.02dpi未満の誤差。モニター変更の前後で出力用`displayTile`のバイト列が同じ。 |
| 実Canvas GPU読戻し4条件 | 8／16bit × 透過有無。実際のMainFrameにICCローダーを注入し、同一HMONITORに別ICCを返す。WM_DISPLAYCHANGE・WM_SETTINGCHANGE・WM_SYSCOLORCHANGE・WM_ACTIVATE後のキャッシュとGPU画素を検証。同一モニターのWM_MOVEでは再取得しない。同じICCではGPUタイルを維持する。 |
| 切り抜き見本と文書 | 切り抜き幾何形状が不変でもICC変更後にキャッシュが変わる。原本画素・ICC・dpi・透過・深度、保存先・未保存状態・Redo・revision・選択・Viewを保持。sRGBへ戻したGPU画素は従来経路と厳密一致。 |

専用CTest `monitor_profiles` は2.59秒で合格した。[専用ログ](focused.log)参照。テスト中のPNG dpiの照合は、ファイル形式のpixels/metre量子化を考慮する条件へ修正している。

## 全体回帰と配布

Release全ターゲットのビルドが成功し、通常回帰133件が167.29秒ですべて合格した（[回帰ログ](regression.log)）。性能ラベル29件と、既知の隔離Window Station作成拒否がある`clipboard_formats`1件は対象外。今回、画素編集・保存の方式やリサンプリングのコードは変更しておらず、性能ラベルの再実行はしていない。旧来の表示ガンマ・JPEG・合成・切り抜き・グリッド・タイル・空キャンバス・保存・コピー・解析の回帰を含む。新規コードのビルド警告はなく、既存の警告は残る。文書のローカルリンク、追加アンカー、重複アンカーも確認済み。

配布用`Aldibas.exe`と`Aldibas-0.1-updated.exe`を更新した。ビルド出力を含む3ファイルのSHA-256一致とFileVersion／ProductVersion=0.1を確認した（[記録](binaries.json)）。サイズは1,793,024バイト、SHA-256は`1B3D99DDA08379FFC32C13098A76B3943DEE2009C3FA4F797C64019832E37E3A`。

## 未実装・未検証

- 現在の表示面とタイルは8bit。ICC変換前の原本は8／16bitを保持するが、高精度の中間面と最後の表示ディザリングを実装したとは扱わない。画面座標でのディザリング、合成後の量子化、パン・倍率・タイル境界・GPU再作成・性能はP02bで検証する。
- OS通知がなくアクティブ化もしない背景でのICC割当て変更は監視していない。[WCS Registry Keys](https://learn.microsoft.com/en-us/windows/win32/wcs/wcs-registry-keys)に従うユーザー／システム両方の変更監視はP02bで扱う。レジストリ変更と実際のICC変更は区別する。
- この環境の実モニター読取りは`NoProfile`、ICC=0バイトだった。別ICCへの切替は注入による自動検証であり、実際の複数モニター間の移動、ユーザー／システムICC割当て、着脱、高DPI、ACM／HDR、測色器による色再現の合格とは区別する（V06）。
- Advanced Color時の「プロファイルなし→sRGB」は[Microsoftの一次資料](https://learn.microsoft.com/en-us/windows/win32/wcs/advanced-color-icc-profiles)に従う。物理・EXTENDEDプロファイルを取り直さず、HDR出力や広色域Advanced Colorの有効化は行わない。[GetICMProfileW](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-geticmprofilew)の契約に従う表示DCの現在プロファイルを使う。

設計は[ADR-0034](../../ADR.md#adr-0034)、機能と残件は[実装ロードマップ](../../ROADMAP_DIBAS64.md#p02a)、処理は[実装仕様](../../SPEC_DIBAS64.md#monitor-profile)に反映した。
