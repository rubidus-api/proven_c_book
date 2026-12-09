**한국어** | [English](README-en.md) — **Proven C Book v0.112.0** — [Pages](https://rubidus-api.github.io/proven_c_book/) — [PDF(ko)](https://github.com/rubidus-api/proven_c_book/releases/download/v0.112.0/proven_c_book-v0.112.0-ko.pdf) · [PDF(en)](https://github.com/rubidus-api/proven_c_book/releases/download/v0.112.0/proven_c_book-v0.112.0-en.pdf) · [HTML.zip(ko)](https://github.com/rubidus-api/proven_c_book/releases/download/v0.112.0/proven_c_book-v0.112.0-ko-html.zip) · [HTML.zip(en)](https://github.com/rubidus-api/proven_c_book/releases/download/v0.112.0/proven_c_book-v0.112.0-en-html.zip) · [웹(ko)](https://rubidus-api.github.io/proven_c_book/ko/) · [Web(en)](https://rubidus-api.github.io/proven_c_book/en/)

# Proven C Book — 프로븐 C 라이브러리와 함께하는 현대적 C 입문

**C의 원리를 배우고, C로 프로그램을 설계하는 데까지 이어지는 책이다.**
처음 배우는 독자에게는 기계와 언어의 바탕을, 입문서를 마친 독자에게는
메모리·오류 처리·라이브러리·프로젝트 구성으로 나아가는 길을 안내한다.

> 포인터와 구조체를 배웠다. 이제 문자열의 길이는 누가 관리하고, 메모리는
> 누가 해제하며, 함수가 실패하면 원래 데이터는 어떻게 되는가?
>
> 이 책은 그 질문에 필요한 원리부터 설명한다. C23을 기본값으로 삼아
> 기계의 표현과 C의 규칙을 연결하고, [proven](https://github.com/rubidus-api/proven_c_lib)
> C 라이브러리와 비교 예제로 **그 규칙을 프로그램 설계에 옮기는 과정**을 보여 준다.

- **현재 판**: v0.112.0 — **초안(draft)**
- **PDF 바로 받기** — [한국어 PDF](https://github.com/rubidus-api/proven_c_book/releases/download/v0.112.0/proven_c_book-v0.112.0-ko.pdf) · [English PDF](https://github.com/rubidus-api/proven_c_book/releases/download/v0.112.0/proven_c_book-v0.112.0-en.pdf) (GitHub 릴리스)
- **HTML판 묶음(zip)** — [한국어](https://github.com/rubidus-api/proven_c_book/releases/download/v0.112.0/proven_c_book-v0.112.0-ko-html.zip) · [English](https://github.com/rubidus-api/proven_c_book/releases/download/v0.112.0/proven_c_book-v0.112.0-en-html.zip) (웹판 · 글꼴 · 라이선스. 풀어서 `ko/book/index.html` · `en/book/index.html` 을 연다)
- **웹으로 읽기** — [한국어](https://rubidus-api.github.io/proven_c_book/ko/) · [English](https://rubidus-api.github.io/proven_c_book/en/)
- **서식 예시(style specimen)** — 책에 쓰이는 모든 장치를 한자리에 모아 둔 견본이다.
  각 요소 옆에 그 이름(웹은 CSS 선택자, 텍스트 판은 함수 이름)이 붙어 있다.
  판을 낼 때 웹판과 함께 갱신된다:
  [웹](https://rubidus-api.github.io/proven_c_book/ko/book/style-specimen.html) ·
  [PDF](https://rubidus-api.github.io/proven_c_book/ko/book/style-specimen.pdf)
- 15부 121장 + 부록 A~Q + 찾아보기 — 한국어판 1,479쪽, 영어판 1,587쪽
- 갱신 내역은 [CHANGELOG.md](CHANGELOG.md)에 있다.

## 입문 다음의 질문까지

C 문법을 익힌 뒤에도 실제 프로그램을 만들 때는 새로운 질문이 생긴다.
버퍼가 가득 차면 거절할지 늘릴지, 함수가 돌려준 포인터는 언제까지 유효한지,
파일을 나누면 무엇을 공개하고 무엇을 숨길지 결정해야 한다.

이 책은 **기계의 표현 → C의 타입과 수명 → 오류와 계약 → 라이브러리와 프로젝트 설계**로
그 질문들을 연결한다. 여기서 계약은 함수의 입력 조건, 결과, 실패했을 때의 약속이다.

| 입문 이후의 질문 | 책에서 다루는 내용 |
| --- | --- |
| 메모리는 누가 얻고 누가 해제하는가? | 수명·소유권·할당기, 수명이 같은 메모리를 묶어 관리하는 아레나 |
| 문자열과 배열의 크기는 어떻게 관리하는가? | 길이와 용량, 데이터를 복사하지 않고 가리키는 뷰, 컨테이너 |
| 함수가 실패하면 무엇이 남는가? | 오류를 값으로 반환하기, 실패 시 원래 상태를 보존하는 설계 |
| 같은 문제를 다르게 설계하면 무엇이 달라지는가? | [간이 JSON의 세 구현](https://rubidus-api.github.io/proven_c_book/ko/book/ch116.html): 순수 C, proven, 중첩을 다루는 명시적 스택 |
| 여러 파일을 하나의 프로젝트로 어떻게 관리하는가? | [빌드와 시험](https://rubidus-api.github.io/proven_c_book/ko/book/ch118.html): 헤더·의존성·공개와 내부의 경계·회귀 시험 |

C로 개발을 계속하고 싶은 독자에게는 이 연결이 다음 단계의 바탕이 된다.
C++는 목적과 도구에 따라 선택하는 다른 언어이며, C 학습의 필수 다음 과정은 아니다.
이 책은 C 안에서 메모리·오류·모듈을 어떻게 설계할지 다룬다.

## 누구에게, 어떻게 읽히는 책인가

- **프로그래밍이 처음이라면:** 앞에서부터 읽는다. 첫 두 부에서는 기계와 표현에
  익숙해지고, 제3부의 [헬로 월드](https://rubidus-api.github.io/proven_c_book/ko/book/ch16.html)에서 첫 프로그램을 만난다.
- **C 입문서를 마쳤다면:** 포인터·수명·변환을 다시 확인하고, 제13부의 [순수 C 프로젝트](https://rubidus-api.github.io/proven_c_book/ko/book/ch100.html), 제14부의 라이브러리
  설계와 [프로젝트 구성](https://rubidus-api.github.io/proven_c_book/ko/book/ch118.html)으로 이어 읽을 수 있다. 장마다 선수 지식이 적혀 있다.
- **이미 C를 쓰고 있다면:** 헷갈렸던 규칙과 설계 선택을 필요한 장에서 찾아 읽는다.
  장 사이의 의존 관계와 용어 대조표가 돌아볼 곳을 안내한다.

각 장은 「먼저 알아야 할 것 → 돌아보기 → 이 장이 끝나면 → 이 장에서 답할 질문」으로
열린다. 설명 사이에 문답·흔한 오해·실제 사례·반례를 두어, 규칙이 성립하는 조건과
그 조건을 어겼을 때의 차이를 함께 읽게 했다.

**부마다 연습문제가 있고, 책 끝에 해답이 있다.** 처음부터 읽는다면 첫 프로그램 앞에
열다섯 장의 배경 설명이 있다. 코드부터 보고 싶다면 헬로 월드를 먼저 살펴보고,
낯선 개념은 앞 장으로 돌아가 읽어도 좋다.

게임·GUI·서버를 완성하는 분야별 제작 교재는 아니다. 그런 프로그램에 필요한
메모리 관리와 오류 처리, 빌드·시험의 기반을 다루며, 분야별 도구와 직접 만드는 경험은
그다음에 더해야 한다.

## proven으로 배우는 설계 습관

제14부는 [proven C 라이브러리](https://github.com/rubidus-api/proven_c_lib)를 사례로
C의 반복되는 문제를 공통 API로 다루는 방법을 보여 준다. C23의 새 기능뿐 아니라
**메모리의 출처, 값의 수명, 실패 후의 상태를 코드에 드러내는 관습**을 다룬다.

- **할당기를 명시한다.** 함수에 전달하거나 객체에 보관해 메모리를 어디서 얻을지 정한다.
- **소유와 빌림을 구분한다.** 길이를 지닌 뷰로 복사를 줄이고, 원본을 언제까지 살려 둘지 설명한다.
- **실패 정책을 나눈다.** 고정 용량에서 거절할지, 일부만 처리할지, 용량을 늘릴지 API로 구분한다.
- **같은 문제를 비교한다.** 간이 JSON 예제에서 크기 검사·오류 처리·복사가 어떻게 달라지고,
  대신 어떤 수명 의무가 생기는지 살펴본다.

이 관습은 proven을 쓰지 않는 코드에도 적용할 수 있다. 라이브러리를 외우는 데서
끝내지 않고, 자기 함수와 자료구조의 약속을 정하는 데 연결하는 것이 이 부의 목적이다.

proven은 호출자의 수명 위반이나 잘못된 할당기 사용을 모두 막아 주지는 않는다.
함께 실린 판의 검증 범위와 도입 시 고려할 점은
[proven 소개](https://rubidus-api.github.io/proven_c_book/ko/book/ch107.html)와 [라이브러리의 경계](https://rubidus-api.github.io/proven_c_book/ko/book/ch115.html)에 설명한다.

## 무엇이 들어 있나

| 부 | 무엇을 하는가 | 이런 장이 있다 |
| --- | --- | --- |
| 1~2부 | 컴퓨터가 어떻게 생겼는지 | 기억의 분화 — 레지스터·캐시·다층의 사다리 / 수의 표현 — IEEE 754라는 계약 / 문자와 텍스트 — 표준 속의 흉터 |
| 3~4부 | 첫 프로그램과 최소 도구 | 헬로 월드 / 컴파일러의 지형 — 현역 C 컴파일러들 |
| 5~6부 | 선언·값·흐름 | **타입의 지도 — 표준이 가른 것들** / 암묵적 변환 — 승격과 통상 산술 변환 / 반복 — 루프와 불변식 |
| 7부 | **기억** | 포인터 / 널 — 삼형제의 정식 취급 / 포인터의 규칙 — 정렬과 프로버넌스 / 다차원 배열 / 수명과 저장 기간 |
| 8~9부 | 자료의 모양과 깊은 구석 | 공용체와 표현 / 실수 — 근사의 수학 / **정의되지 않은 동작** |
| 10부 | 구성 | **이름의 세계 — 네 이름 공간과 세 축** / **이름 충돌을 다루는 법 — 접두어에서 `namespace`까지** / 전처리기와 번역 단계 / 함수를 값으로 |
| 11부 | **C 로 흉내 내는 객체 지향** | 표를 짓는 법 --- 다형성과 상속 / 동적 가상 테이블 --- 짓고, 봉인하고, 찾는다 / 간접 호출의 비용 --- 재고, 줄이고, 지킨다 / C 로 지은 객체들 --- 사례와 논문 |
| 12부 | **표준 라이브러리 정독** | 스트림의 실제 / 신호 `<signal.h>` / 비지역 점프 `<setjmp.h>` / 로케일 두 장 / 와이드 문자 두 장 / 실무의 유니코드 / 할당자의 속 |
| 13부 | **순수 C 로 끝까지 짓기: `sumcsv`** | 무엇을 만들 것인가 — 요구에서 명세로 / 파서와 경계 정책 / 넘침 없는 합산 / 입출력 경계 / 파일 나누기·Makefile·골든·회귀 시험 / 요구 확장의 마찰 |
| 14부 | **proven으로 보는 라이브러리 설계** | 50년째 출하되는 다섯 가지 버그 / 오류는 값이다 / 할당은 매개변수다 / 세 판으로 짜 보기 — 간이 JSON |
| 15부 | 실전으로 이어가기 | 실전의 C / 빌드와 시험 — 여럿이 짓는 프로젝트의 구조 / 일이 굴러가는 방식 / 임베디드의 도구 상자 / 모던 C 총정리 |

부록은 열일곱이다. 조회용 다섯(연산자, `printf`·`scanf` 서식, 암묵 변환, 더
읽을거리와 표준 문서, C 문법 전문(EBNF))에 더해, 표준 라이브러리 요람과 C23 요약,
그리고 기계 쪽을 다루는 묶음 — 덤프 읽기, 실행 파일 형식, OS 없이 도는 C, 부팅,
장치를 잇는 선, 디스크의 배치, 재어 보는 기계, **기억을 다스리는 장치들**이 있다.

## 이 책이 다른 점

- **실행 결과를 예제에서 가져온다.** 지면에 실리는 예제 281개의 실행 결과는
  검증 스크립트가 캡처한다. GCC 14 기준 전수 검증과 Clang 22.1 교차 검증을 기록하며,
  교차에서 건너뛴 5건의 이유는 [건너뜀 목록](docs/example-cross-skip.tsv)에 남긴다.
- **표준의 규칙과 실측을 구분한다.** 최적화 수준에 따라 달라지는 실행이나
  메모리 접근 비용을 코드로 확인하고, 관찰한 환경을 밝힌다. 특정 기계에서 나온
  결과가 모든 C 구현의 약속은 아니라는 점도 함께 설명한다.
- **C23을 기본값으로 설명한다.** `bool`·`nullptr`·`[[noreturn]]`·
  `<stdckdint.h>`를 필요한 문맥에서 배우고, 기존 코드의 관행과 차이를 살펴본다.
- **두 판을 함께 낸다.** 한국어판과 영어판, 그리고 예제까지 판마다 갈라
  둔다(영어판은 주석과 출력 문구가 영어인 `examples-en/` 트리). 두 트리 모두
  매 빌드마다 전수 검증한다.
- **AI를 보조 도구로 삼아 집필했다.** 구성·방침·수록 여부는 저자가 정하고
  검토했다. 실행 예제와 지면의 코드 조각에는 각각 검사를 적용하며, 서술의 정확성과
  오류 수정의 책임은 저자에게 있다.

> **검증이 뜻하는 범위.** 위의 검증은 *예제가 이 환경에서 빌드되고 돌며, 지면의
> 출력이 그 실행에서 나왔다*는 사실까지다(x86-64 리눅스, GCC 14.2 기준 전수 ·
> Clang 22.1 교차, 건너뜀 5건). 이는 책의 모든 서술에 대한 표준 적합성 감사도,
> 보안 감사도, 대규모 실사용 검증도 아니다. 서술의 근거는 표준 조항과 1차 자료로
> 따로 대며, 함께 실린 proven 라이브러리의 검증 범위와 한계는 위의 소개·경계
> 장에 설명한다.

## 장 사이의 의존 관계

각 장 서두의 「먼저 알아야 할 것」이 곧 의존 선언이라, 그것을 그대로 뽑아 관계도로
그린다. 관계도는 *원고에서 생성하며*, 원고의 의존 선언이 바뀌면 다시 만든다.

[![장 사이의 의존 관계](docs/dependency-graph.svg)](docs/DEPENDENCIES.md)

가로축에는 장을 순서대로 놓고, 호 하나가 의존 하나다 — 왼쪽(기댄 곳)에서
오른쪽(그 장)으로 걸린다. 호가 길수록 멀리서 끌어오는 것이고, 점이 클수록 여러
장이 그 장에 기댄다. 뒤 장에 기대는 자리가 있으면 붉은 점선으로 드러난다.

- 표로 보기 — [DEPENDENCIES.md](docs/DEPENDENCIES.md) · [English](docs/DEPENDENCIES-en.md)
- 더 잔 눈금 — [절 단위 지도](docs/SECTIONS.md): 절별 앞질러 참조·난이도·성격·분량
- 용어 — [한국어–영어 대조표](docs/TERMS.md): 개념어와 그 정의 장
- 다시 만들기 — `python3 scripts/make-depgraph.py`, `scripts/section-map.py`, `scripts/check-terms.py`

## 예제 직접 돌려 보기

본문에 실린 예제는 전부 이 저장소에 있고, 한 번에 빌드·실행해 볼 수 있다.

```sh
scripts/verify-examples.sh              # 한국어판 예제 전수 빌드 + 실행 + 출력 캡처
scripts/verify-examples.sh examples-en  # 영어판 예제 트리
CC=clang scripts/verify-examples.sh     # 다른 컴파일러로 교차 검증
```

- C23 컴파일러가 필요하다. *실제로 재 본 것은* GCC 14.2(전수 통과)와 Clang 22.1(5건
  건너뜀)이다 — 그 아래 판은 시험하지 않았으므로 통과를 약속하지 않는다.
- `#include <proven...>`을 쓰는 예제는 `vendor/proven`이 자동으로 함께
  빌드된다.

> 원고(Typst 소스)와 조판 스크립트는 공개하지 않는다. 저장소의 `scripts/`에는
> 예제 검증과 점검 도구만 둔다. 이 저장소가 담는 것은 예제 코드와 책의 문서다.
> 완성된 책은 릴리스(PDF · HTML판 zip)와 GitHub Pages(웹판)로 낸다.

## 구성

```
docs/        책의 문서와 검사 자료(의존 관계도 · 절 지도 · 용어 · 측정값 · 기준선). 웹판은 gh-pages 가지에만 있다
examples/    본문의 실행 예제 (여러 파일을 쓰는 시연 포함)
examples-en/ 같은 예제의 영어판 (주석·문자열·출력이 영어)
scripts/     예제 검증 스크립트
vendor/      proven 라이브러리 스냅샷 (예제 링크용)
```

## 질문과 의견

내용에 관한 질문은 [질문 게시판(Q&A Discussions)](https://github.com/rubidus-api/proven_c_book/discussions/categories/q-a)에,
틀린 설명이나 오탈자는 [이슈](https://github.com/rubidus-api/proven_c_book/issues)에 남겨 주기 바란다.
한국어와 영어 어느 쪽이든 좋다. 시간이 되는 대로 확인하고, 답변과 수정 기록을 함께 남긴다.

## 라이선스

- **본문**(생성된 PDF·HTML): **CC BY-NC-SA 4.0** — 저장소의
  [LICENSE](LICENSE)가 정본이다. 출처를 밝히면 공유·개작할 수 있으나
  영리 이용은 불가하며, 개작물에도 같은 라이선스를 적용해야 한다.
- **예제 코드**(`examples/`, `examples-en/`, `scripts/`): **MIT** — [LICENSE-CODE](LICENSE-CODE).
  책에서 배운 코드는 제약 없이 가져다 쓸 수 있다.
- `vendor/proven/`: 원저작물의 라이선스를 따른다.

자세한 안내는 [LICENSE-NOTICE.md](LICENSE-NOTICE.md)에 있다.

---

초안이므로 오류가 남아 있을 것이다. 틀린 서술, 동작하지 않는 예제, 오탈자를
이슈로 알려 주면 고맙게 반영한다. 연락은 rubidus@gmail.com.
