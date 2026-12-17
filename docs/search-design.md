# VAULT search design

Decided in S1 (before M14 storage, as the roadmap asks). M14's schema follows this.

## What is searched
In this order of importance (a match in an earlier field ranks higher):
1. Title
2. Description
3. Website
4. Username
5. Tags, then category name
6. Notes

**The password is never searched**, and never shown in results.

Within one field, a better match ranks higher: the whole field, its start, the start of a word
(including a capital inside a word: "hub" in "GitHub"), initials ("db" = "Demo Bank"), anywhere
(2+ letters), then a near miss (1 typo in words of 4+ letters, 2 in words of 8+). Several words
must all match, each anywhere. Capitals and accents are ignored ("cafe" finds "Café").
Equal matches keep the list's chosen sort order.

Filters can be typed with words: `tag:` `cat:` (or `category:`) `site:` `is:fav` `no:password`
`no:website` `no:category`.

The rules live in `src/core/search.*` with tests in `tests/test_search.cpp`.

## Where it runs
In memory, on the unlocked vault only. Nothing is indexed on disk. After M15, entries are
decrypted once at unlock (as the rest of the app needs anyway); searching never decrypts
anything extra and never touches the database. Locking clears everything.

## What results show
- The matched letters of the title and the row's second line are highlighted.
- A match in a field the row doesn't show says where it was found: "Found in description",
  "in tags", "in category" or **"Found in notes"**.
- **Note text is never shown in results**, only "Found in notes". Opening the item shows the
  notes on purpose; search results can list many items at once, and the Ctrl+K palette appears
  over everything, so with screen sharing or someone behind you a search would otherwise show
  pieces of several notes you never meant to open.

## Search history
The last few searches are kept **in memory only**, never written to disk, and wiped on lock:
searches can themselves contain sensitive words.

## Choosing where to search (S1 step 4; since F1 the "Search in" chip)
- The **Search in ▾** chip (F1) offers Title, Description, Website, Username, Tags, Category,
  Notes; none ticked = every field. Typed `in:title`, `in:notes`, ... do the same (also in the
  Ctrl+K palette). There is no Password chip: the password is never searched.
- With fields chosen, the results are split into sections ("In title", "In notes", ...), most
  important field first, each best match first. An item is listed in **every** section of a
  field it was found in, so a match in the notes is never hidden behind a better one.
- In All fields mode a row says every field it was found in that it doesn't show, e.g.
  "Found in description, notes". Still only *where*, never the text found there.
- They reset when the search is cleared and on lock. Grouped results can't
  be rearranged (an item may be listed twice).

## Filters (F1, Gmail-style)
- **The search text is the only place filters live.** The chips under the search box
  (Category, Tags, Favorites, Missing, Updated, Search in) and the **Search options** form (the
  sliders button in the box) only read it and write it, through the core's `set_filter`,
  `set_switch` and `without_filters`. So what filters the list is always visible and editable as
  text, and the chips, the form and the box can never disagree.
- The language: `tag:a,b` / `cat:a,b` (comma = either; separate filters = both), quoted values
  (`tag:"road trip"`), `site:`, `user:`, `is:fav`, `no:password|website|category`,
  `updated:7d|30d|>1y` (measured from "now", which the app passes in), `in:<field>`, `-word`
  (a clear match in a searched field drops the item; a near miss doesn't). An unknown or empty
  value stays an ordinary word.
- **Ranking:** the most matches first (each search word, each ticked tag it has, a ticked
  category), then the best field the words were found in, then the chosen sort.
- Nothing here changes what is searched: never the password; notes are searched but their text
  is never shown. The form's fields and the chips reset on lock, like the search box.
