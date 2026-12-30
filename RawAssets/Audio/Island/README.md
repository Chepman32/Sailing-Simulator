# Island voices and footsteps

The 396 masters are mono 48 kHz, 16-bit PCM WAV files. Import with `desktop/Tools/import_island_audio.py` after the Meridian audio routing assets exist. The importer assigns the resident lines to `SC_NPC` with `SA_NPC` spatial attenuation. The player and nearby residents share the walking samples and keep separate shuffle histories.

## English dialogue

For `SW_Talk_{actor}_{line}.wav`, match the two-digit line number across a pair. June and Miles start conversations. Rae and Finn answer. Each person keeps the same voice when the player approaches.

| Line | June | Miles |
| --- | --- | --- |
| 01 | Hey, did you ever find your sunglasses? | Did you find those sunglasses in the end? |
| 02 | You still owe me a coffee, you know. | Hey, you owe me a coffee. |
| 03 | Who's got the little boat with the yellow sail? | Whose boat is that? The little one with the yellow sail. |
| 04 | Are we still going out before breakfast? | We still heading out before breakfast? |
| 05 | Wait, you caught that thing off the pier? | You caught that off the pier? Seriously? |
| 06 | I saw a turtle right under the boat. | There was a turtle right under my boat. |

| Line | Rae | Finn |
| --- | --- | --- |
| 01 | Yeah, they were on my head. | Yeah, in the fridge. Don't ask. |
| 02 | I know, I know. You want one now? | Fair enough. You still take two sugars? |
| 03 | That's my brother's. He made it himself. | That's Jo's. She just painted the hull. |
| 04 | Well, that depends. How early's breakfast? | Yeah, as long as you bring the coffee. |
| 05 | Uh-huh, right off the end. | Yeah, on a piece of bread, too. |
| 06 | Oh, the big one? It's back? | Oh yeah? Did it have a mark on its shell? |

| Line | All four voices |
| --- | --- |
| 07 | Hey there! |
| 08 | How's it going? |
| 09 | How's the weather out there? |
| 10 | Good to see you. |
| 11 | Hey, need a hand? |
| 12 | Take care. |
| 13 | See you around. |

Sound continuations of the original four voices add 56 lines per voice. Lines 14–59 also play in ambient pairs, with even lines preceding odd replies. Lines 60–69 include condition-specific greetings. The runtime transcript and selection rules are in `SailingMeridianAudio.cpp`.

## Contacts

Each `Walk` and `Run` file holds one footfall. Each surface has variants 01–06 per gait. `Deck` is the yacht, `Wood` is a timber pier, and `Sand`, `WetSand` and `Water` cover the shoreline. The other banks are `Grass`, `Rock`, `Asphalt`, `Tile` and `Metal`.

The voices and foley were generated with OpenAI Sound. The masters were cut, filtered, gain matched and faded individually. Soft contacts include a low-frequency body impact from the deck takes. Water includes the existing coastal wading recordings. Dry sand includes the existing CC0 Meridian sand clips 02, 04 and 05. See [asset credits](../../../public/models/README.md) for the original sources.
