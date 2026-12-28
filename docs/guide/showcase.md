# 실사 시연 장면

넓은 도심과 실내를 실제 사진처럼 보여 주는 장면 둘을 만들고, 래스터·레이트레이싱·경로 추적으로 찍는다.
에셋은 크기(약 1.3 GB) 때문에 저장소에 넣지 않고, 아래 도구가 원래 자리에서 받아 바꾼다.

| 장면 | 에셋 | 라이선스 |
|---|---|---|
| 파리 거리 | Amazon Lumberyard **Bistro** (NVIDIA ORCA), pbrt-v4 판 | CC-BY 4.0 |
| 욕실 (집 실내) | **Contemporary Bathroom**, Mareck (Blend Swap 13303), pbrt-v4 판 | CC0 |

둘 다 [mmp/pbrt-v4-scenes](https://github.com/mmp/pbrt-v4-scenes)에서 받는다 (커밋은 `fetch_assets.sh`에 고정).

![욕실, 경로 추적 표본 160개](../media/showcase/bathroom-main.jpg)

![파리 거리 카페, 경로 추적 표본 64개](../media/showcase/bistro-cafe.jpg)

![파리 거리 빵집, 경로 추적 표본 64개](../media/showcase/bistro-street.jpg)

세 장 모두 Prism Engine의 경로 추적 방식으로 그렸다(1280×720, 잡티 거르기 켬).
욕실: Contemporary Bathroom, Mareck, CC0. 파리 거리: [Amazon Lumberyard Bistro](http://developer.nvidia.com/orca/amazon-lumberyard-bistro), ORCA, Amazon Lumberyard, 2017, [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/), glTF로 바꾸어 다시 그림.

## 출처 표기 (사진·영상에 쓸 때)

- Bistro: "Amazon Lumberyard Bistro, Open Research Content Archive (ORCA), Amazon Lumberyard, 2017 — http://developer.nvidia.com/orca/amazon-lumberyard-bistro, CC-BY 4.0". 하늘 그림은 장면에 딸린 HDRI Haven(지금 Poly Haven, CC0) 것이다.
- Contemporary Bathroom: Mareck (Blend Swap 13303), CC0. 벽 그림 두 장(`smoke.png`·`hurricane.png`)은 NASA Goddard Space Flight Center의 flickr 사진(CC-BY)이고, pbrt 장면 주석에 Vanessa Pike-Russell의 flickr 사진도 적혀 있다.

## 받고 바꾸기

```sh
tools/showcase/fetch_assets.sh ~/prism-showcase
```

`pbrt2gltf.py`가 pbrt-v4 장면(.pbrt, PLY, PNG)을 glTF 2.0으로 바꾼다. 파이썬 표준 라이브러리만 쓴다.

- 재질: diffuse·coateddiffuse·conductor·measured·diffusetransmission·mix를 금속·거칠기 재질로 어림한다 (pbrt 거칠기 r → glTF r^¼).
- 유리(dielectric): `--glass real`(기본)은 빛 투과 재질로 바꾼다. 닫힌 메시는 속이 찬 유리(굴절), 판 한 장은 얇은 유리가 된다. `--glass hide`는 빼고, `--glass dark`는 어두운 반사면으로 둔다.
- 알파 그림은 `alphaMode` MASK가 되고, 엔진에서는 재질의 `비침`이 `오려 내기`가 된다.
- 면광(AreaLightSource)은 재질의 빛과 `<이름>.lights.json`의 면광 목록이 된다. 카메라(LookAt·화각)도 거기 적는다.
- 하늘 EXR(pbrt-v4의 같은 넓이 팔면체)은 돌림을 구워 엔진이 읽는 등장방형 `.hdr`로 바꾸고, 해 방향을 적는다.

## 사진 찍기

```sh
cmake --build --preset native --target prism_render
python3 tools/showcase/build_scenes.py --assets ~/prism-showcase --out shots --size 1920x1080 --samples 128
```

`prism_render 대본.json`은 창 없이 Vulkan으로 에디터를 띄워 대본의 명령을 차례로 돈다. 명령은 에디터·MCP와 같다
(`scene.new`, `file.import`, `scene.create`, `render.settings`, `viewer.camera.set`, `view.screenshot` …).
`build_scenes.py`가 장면마다 대본을 만들고 돌린다: 가져오기, 도시 숨기기(`view.isolate`), 창 하늘빛·전구 광원,
프로브 볼륨, 렌더 설정, 카메라 몇 자리, 그리기 방식 셋. 씬은 `<받은 폴더>/<장면>.prism.json`으로도 남긴다.

- `view.screenshot`의 `samples`는 같은 카메라로 여러 번 그려 쌓는다: 경로 추적 표본, TAA, 픽셀 GI가 모인다.
- `viewer.camera.set`의 `eye`는 눈 자리를 주면 `target`을 보도록 방위·각·거리를 잰다 (실내 눈높이 사진).
- 노출은 바로 적응하게 해 두어(`adapt_up`·`adapt_down` 50) 표본 수가 달라도 밝기가 같다.
- 사진을 저장하지 못하면 `prism_render`가 까닭을 알리고 실패로 끝난다.
- 소프트웨어 Vulkan(lavapipe)에서도 돈다. 1920×1080 경로 추적은 표본 하나에 몇 초 걸린다.
