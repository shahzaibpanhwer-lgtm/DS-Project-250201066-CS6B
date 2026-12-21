# Sample dataset (committed)

`games_2k.uci` holds the **first 2,000 games** of the full dataset: real
rated games from the Lichess Open Database (CC0), cut to their first 30
plies. It is committed to the repository on purpose, so that a fresh clone
can run the tests and the explorer **without downloading anything**:

```bash
make test        # unit tests + cross-check + replay check on this file
make demo        # the interactive explorer on this file
```

The full slices (10k to 100k games) stay out of git, because they are
generated and large (about 15 MB for 100k). See README section 4.2.

## Where it comes from

```bash
python3 data_scripts/prepare_dataset.py \
    --input data/raw/lichess_db_standard_rated_2013-01.pgn.zst \
    --out-dir data/processed --sizes 2000,10000,25000,50000,100000
cp data/processed/games_2k.uci data/sample/games_2k.uci
```

Because the converter writes games in archive order, this file is exactly
the first 2,000 lines of `games_100k.uci`.

## What is in it

Measured with `python3 data_scripts/verify_dataset.py data/sample/games_2k.uci`:

| Property | Value |
|---|---|
| Games | 2,000 (all replayed legally) |
| Mean plies per game | 29.14 |
| Positions reached | 58,290 |
| Distinct move-sequence prefixes (trie nodes, excluding the root) | 49,003 |
| Distinct positions (hash table entries) | 48,064 |
| Peak transposition saving | 13.2% at ply 5 |

Size: about 290 KB.
