# HybridBob

3:2 プルダウンの 24p 映像に 60i のテロップ(ロールするスタッフクレジットなど)が重なった 29.97i 素材を、60p にする AviSynth+ プラグインです。AviSynth のスクリプト関数 `HybridBob` を元にしていて、同じ名前と引数でそのまま置き換えられます([元になった関数](#元になった関数))。

- テロップの範囲は、QTGMC 相当の処理で 60p にします。
- 残りの映像は、3:2 の並びに合わせてフィールドを組み直します。

QTGMC と、その処理に使う mvtools2・masktools2・RgTools・nnedi3 の必要な部分を 1 つの DLL に収めました。`HybridBob` のために、これらを別に用意する必要はありません。`Prefetch` にも対応しています。

## 使い方

[Releases](https://github.com/DeepRegular/HybridBob/releases) の zip を展開し、`x64/HybridBob.dll` を `plugins64+` に入れて、これまでどおり呼びます。

```
b0 = HybridBob(0, txt_area=280, top=false)
b1 = HybridBob(1, txt_area=280, top=false)
...
Prefetch(8)
```

**スクリプト側にある `function HybridBob` は消してください。** プラグインフォルダーから自動で読み込む場合、関数が残っているとそちらが優先され、プラグインは使われません。消せない場合は、`HybridBob_HybridBob(...)` と呼ぶと必ずプラグインが使われます。このとき DLL のファイル名は変えないでください。

### 引数

`HybridBob(clip, int frame_ref, int "txt_area", string "bob_func", bool "top", bool "show", string "preset")`

| 引数 | 既定値 | 意味 |
|---|---|---|
| `frame_ref` | 必須 | 3:2 の位相です。5 で割った余り(0〜4)を使います。 |
| `txt_area` | 高さ 1080 なら 256、ほかは高さの 1/4 | テロップの範囲の高さです。 |
| `bob_func` | なし | テロップの範囲に使う bob を文字列で指定します。省くと内蔵の処理を使います。 |
| `top` | `false` | `true` にすると、画面の上側をテロップの範囲にします。 |
| `show` | `false` | `true` にすると、テロップの範囲に色を付けて表示します。 |
| `preset` | `"Fast"` | 内蔵の処理の画質です。元の関数にはない引数で、`bob_func` とは同時に指定できません。 |

`preset` には、QTGMC の `Slower` / `Slow` / `Medium` / `Fast` / `Faster` / `Very Fast` / `Super Fast` を指定できます。

内蔵の QTGMC 相当の処理だけを使うこともできます。変えられるのは `preset` だけで、QTGMC のほかの引数はありません。

```
HybridBob_Bob(preset="Fast")
```

### 必要なもの

- 64bit の AviSynth+
- 8〜16bit の planar YUV(YV12、YV16、YV24、YUV420P10 など)。YUY2、RGB、32bit float は使えません。
- 3 フレーム以上のクリップ

普段お使いの mvtools2 や QTGMC と一緒に読み込んでも衝突しません。

## `bob_func` は省くほうが速い

- 位相を変えて 5 回呼ぶ使い方では、テロップの bob が 5 回とも同じ計算になります。`bob_func` を省くと、この計算を 1 回にまとめます。
- `bob_func` を指定すると、まとめません。QTGMC などのプラグインとスクリプトも別に必要です。

1440x1080 の放送素材での実測です(4 コアの仮想マシン、Wine 上、2 回以上測った最短値)。元の関数は QTGMC 3.396 で動かしました。

| | 元の関数 | このプラグイン |
|---|---|---|
| 5 位相を混ぜて約 2400 コマ | 42.3 秒 | 7.6 秒 |
| 同じく `Prefetch(4)` | 14.9 秒 | 3.9 秒 |
| 1 位相だけ、480 コマ | 8.5 秒 | 5.9 秒 |
| 同じく `Prefetch(4)` | 3.5 秒 | 2.1 秒 |

8bit の素材と AVX2 対応の CPU では、重い処理を書き直した版で動きます。10bit 以上や AVX2 のない CPU でも使えますが、速くなる度合いは小さくなります。使う命令は CPU に合わせて自動で選びます。

## 元になった関数

このプラグインは、putin さんがブログ「メモ置き場」で 2012 年に公開したスクリプト関数を C++ で書き直したものです。もとは AutoVfr と組み合わせて使う 60fps 化関数の例として紹介されていました([紹介記事](https://web.archive.org/web/20240211013414/http://putin999.blog.fc2.com/blog-entry-31.html)、[HybridBob.avs](https://web.archive.org/web/20240211013512/http://putin999.web.fc2.com/HybridBob.avs)。どちらも Internet Archive の保存ページ)。位相ごとのフィールドの組み方、引数の意味と既定値は、この関数に従っています。

```
Function HybridBob(clip c, int frame_ref,int "txt_area",string "bob_func",bool "top",bool "show")
{
    h=c.height()
    bob_func = Default (bob_func , """QTGMC(preset="fast")""")
    txt_area=default(txt_area,(h==1080)?256:h/4)
    txt_area=(txt_area%2==0)?abs(txt_area):abs(txt_area-1)
    top=default(top,false)
    show=default(show,false)
    crop_base=(top==false)?0:txt_area
    crop_txt=(top==false)?h-txt_area:0
    num=frame_ref%5
    s1=select(num,0,0,0,1,1)
    s2=select(num,3,2,2,4,3)
    c_d=c.crop(0,crop_base,0,h-txt_area).DoubleWeave()
    c_s=Eval("c_d.Trim(0,-1)."+bob_func).trim(0,-1).AssumeFPS(c_d)
    c_e=Eval("c_d.Trim(c_d.framecount-1,-1)."+bob_func).trim(0,-1).AssumeFPS(c_d)
    base=(num==1||num==4)?SelectEvery(c_d,5,s1,s1,s2,s2,s2):SelectEvery(c_d,5,s1,s1,s1,s2,s2)
    count=base.framecount()-1
    base=(num==4)?c_s++ base.trim(0,count-1)
            \:(num==3)?c_s++ base.trim(0,count-2)++c_e
            \:(num==2)?base.Trim(1,0) ++c_e
            \:base
    txt=c.crop(0,crop_txt,0,txt_area)
    txt=Eval("txt."+bob_func)
    txt=(show==false)?txt:txt.coloryuv(gain_v=32)
    return (top==false)?StackVertical(base,txt):StackVertical(txt,base)
}
```

元の関数は、テロップの範囲の処理を QTGMC に任せています。プラグインでは、その部分も DLL に内蔵しました。

## 元の関数との違い

内蔵の処理は、QTGMC 3.396 の同じプリセットと同じ結果になります(手元の素材では、7 つのプリセットすべてで全コマ一致)。別の版の QTGMC をお使いだった場合は、少し違う可能性があります。

`HybridBob` 全体で元の関数と違うのは、クリップの末尾だけです。

- **コマ数**: 必ず入力の 2 倍になります。元の関数では、位相 0〜2 で 1〜3 コマ多くなることがあります。
- **末尾の絵**: 位相 2 は最後の 1 コマ、位相 3 は最後から 2 コマ目が違うことがあります。

`Prefetch` のスレッド数や再生の順番を変えても、結果は変わりません。

## 知っておくとよいこと

- 4:2:0 の素材では、`txt_area` を 4 の倍数にしてください。そうでないと、色差のフィールドの上下が入れ替わります。元の関数も同じです。
- 試験は Linux の Wine 上で、1 本の放送素材(48 フレーム)と、それを切り出したり変換したりしたもので行いました。実機の Windows では未確認です。

## 仕組み

QTGMC のスクリプトは入れておらず、同じ手順を C++ で組み直してあります。

mvtools2 と nnedi3 のフィルターは、1 つを複数のスレッドから同時に呼べません。そのまま 1 つの DLL に入れると、AviSynth+ の保護が内側のフィルターまで届かず、`Prefetch` で落ちます。そこで、同じフィルターをいくつか用意しておき、空いているものを使うようにしました(`src/pool.cpp`)。

次の処理は、結果を変えずに速くしてあります。高速化のためにもとのソースへ手を入れた箇所には、`[HybridBob]` と書いてあります。

- 動き探索では、最大 8 個の候補をまとめて比べます(`src/mvtools/BlockKernels_avx2.cpp`)。
- masktools の表引きは、式の直接計算に替えました。計算結果が表と 65536 通りすべて一致したときだけ使います(`lutxy_avx2.cpp`)。
- 縦方向に何度も重ねていた膨張と収縮は、1 回で済ませます(`src/vertical.inl`)。

内部のフィルターは `HybridBob_` で始まる名前で登録されます。`HybridBob_Bob` 以外は、直接呼ぶためのものではありません。

## ビルド

Linux で `./build-linux-cross.sh` を実行します。clang・lld・llvm(llvm-ml と llvm-rc)、nasm、cargo-xwin が展開する MSVC SDK が必要です。

## ライセンス

全体は GPL-2.0 です(`LICENSE`)。もとにしたソースは次のとおりです。使わない部分を削り、フィルターの名前と登録のしかたを変えています。各作者による版ではないので、不具合はこちらのリポジトリへお知らせください。

| もとのソース | 版 | ライセンス |
|---|---|---|
| [QTGMC 3.396](https://github.com/realfinder/AVS-Stuff)(処理の手順) | fae56f8 | GPL-2.0 |
| [mvtools](https://github.com/pinterf/mvtools) | e14a4ff | GPL-2.0-or-later |
| [masktools](https://github.com/pinterf/masktools) | 29a1074 | MIT(`src/masktools/LICENSE`) |
| [RgTools](https://github.com/pinterf/RgTools) | 207d6ad | MIT(`src/rgtools/LICENSE`) |
| [NNEDI3](https://github.com/jpsdr/NNEDI3) | v0.9.4.71 | GPL-2.0-or-later(`src/nnedi3/gpl.txt`) |

NNEDI3 からは、64bit 用の補間処理だけを取り込みました。次の 2 つは外してあります。

- **内蔵のスレッド機能**: 並列処理は AviSynth+ の `Prefetch` で行うため、不要です。
- **AVX-512 用の処理**: 動作を確認できる CPU が手元にないためです。AVX2 までの処理は残しています。

# English

An AviSynth+ plugin for 29.97i video that mixes 3:2 telecined 24p with true 60i titles, such as rolling credits. It returns 59.94p: the titles are bobbed with motion compensation, the rest is put back together from matching fields.

It is a C++ rewrite of the AviSynth script function `HybridBob` ([listed above](#元になった関数)), [published by putin in 2012](https://web.archive.org/web/20240211013414/http://putin999.blog.fc2.com/blog-entry-31.html), and takes the same arguments. The parts of QTGMC, mvtools2, masktools2, RgTools and nnedi3 that it needs are built into the one DLL.

Unpack the zip from [Releases](https://github.com/DeepRegular/HybridBob/releases) and copy `x64/HybridBob.dll` to `plugins64+`.

```
HybridBob(0, txt_area=280, top=false)
...
Prefetch(8)
```

- `frame_ref` is the 3:2 phase, 0 to 4. `txt_area` is the height of the title area, at the bottom or, with `top=true`, at the top.
- `preset` ("Slower" to "Super Fast", default "Fast") sets the quality of the built-in bob. `HybridBob_Bob(preset="Fast")` is that bob on its own.
- Leave out `bob_func` if you can. With the built-in bob, calls for several phases of one clip share the work.
- Remove any script function named `HybridBob`: it takes precedence over an autoloaded plugin. If you cannot, call `HybridBob_HybridBob(...)` instead.
- Needs 64-bit AviSynth+ and planar YUV with 8 to 16 bits.

In our tests the output matched the script function with QTGMC 3.396, except for up to one frame near the end of the clip and the frame count, which is now always exactly twice the input. `Prefetch` does not change the output. Tested under Wine, not yet on a real Windows machine.

Licensed under GPL-2.0; the table above lists the sources and their licenses. This is not a release by the original authors.
