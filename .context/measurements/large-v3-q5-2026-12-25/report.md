# Large v3 Q5 against full-size Large v3 and Turbo Q5

25 December 2026, M4 Pro with 24 GB of memory. Run with [compare-models.py](../../../src/desktop/compare-models.py) and Player's transcription helper in Standard mode.

**Decision.** Large v3 Q5 replaces full-size Large v3 in the list of models. It came close to the full-size file with half the memory and about a third of the download. Turbo Q5 stays recommended: neither Large model beat it here, and both took about twice as long. There is no reason to offer a "more accurate" choice.

| | Large v3 | Large v3 Q5 | Turbo Q5 |
| --- | ---: | ---: | ---: |
| Download | 3.10 GB | 1.08 GB | 574 MB |
| English, difference from reference subtitles (1,825 words) | 6.7% | 7.7% | 7.1% |
| Japanese, key terms found (one episode) | 40 of 56 | 39 of 56 | 45 of 56 |
| Japanese, reference lines with no caption nearby | 13 | 15 | 12 |
| Time for one minute of audio, two runs | 12.3 s, 12.6 s | 13.1 s, 12.4 s | 5.7 s, 6.9 s |
| Peak memory | 4.3 GB | 2.2 GB | 1.0 GB |

Text difference from full-size Large v3, where there was no reference in the spoken language:

| Sample | Large v3 Q5 | Turbo Q5 |
| --- | ---: | ---: |
| Japanese A, 240 s | 21.7% | 20.3% |
| Japanese A, whole episode | 11.2% | 21.8% |
| Japanese B, 240 s | 9.8% | 20.9% |
| Mandarin, 240 s | 14.7% | 20.8% |
| Spanish, 240 s | 1.6% | 5.4% |

On the CPU alone, one minute of English took 23.6 s and 1.5 GB with Turbo Q5, and 8.8 s and 0.9 GB with Small Q5.

## Limits

- The English references are edited subtitles, which leave words out and paraphrase. The gaps between models are 7 to 18 words, too few to rank them.
- The key terms were chosen in an earlier study of Turbo's output, which can favor Turbo.
- The Mandarin and Spanish figures show how much the models disagree, not which one is right.
- Other work ran during the longer accuracy runs, so the times above come from separate runs on an idle Mac.
- The Q5 file was made from the full-size weights with whisper.cpp's quantize tool. Its SHA-256 matches the published file.
