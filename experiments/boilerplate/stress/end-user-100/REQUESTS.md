# 100 end-user requests

Each entry contains the exact English sent to the production runner.

## H001 · Inventory desk

List each SKU whose most recent on-hand reading is below three. Use the last reading in file order. Alphabetize the SKUs.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H002 · Inventory desk

I need one reorder alert per SKU when stock first reaches two or fewer. A reading of five or more rearms that SKU. Write the SKU at each alert in event order.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H003 · Inventory desk

Find the biggest drop between consecutive readings for each SKU. Ignore increases and unchanged readings. List SKU and positive drop size, largest drop first, breaking ties by SKU.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H004 · Inventory desk

For each aisle, give me the number of distinct SKUs ever seen there and the lowest reading from that aisle, sorted by aisle name.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H005 · Inventory desk

Show the SKUs that have appeared in more than one aisle, with how many aisles each visited. Sort by SKU.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H006 · Inventory desk

Make two pick lists from the last reading for each SKU. Put zero-stock SKUs in the first file and SKUs with one or two left in the second. Alphabetize each list.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H007 · Inventory desk

Find stale scanner repeats. When the same SKU's previous reading in its own history had the same aisle and quantity, print the current SKU and reading number. Keep file order.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H008 · Inventory desk

For each aisle show its two lowest distinct observed quantities, lowest first. Skip repeats and list aisles alphabetically. Print aisle and quantity.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H009 · Inventory desk

Which SKUs recovered from zero? Write each SKU and the reading number of its first positive reading after it had reached zero. Sort by recovery reading.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H010 · Inventory desk

Turn the scanner file into an aisle manifest. Walk the rows backwards and output each aisle the first time you encounter it in that backwards scan.

The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H011 · Finance reconciliation

Pair each book entry with the earliest remaining bank entry of the same reference and signed amount. Write the line numbers of all unpaired entries from either side in original order.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H012 · Finance reconciliation

Compare signed totals per reference. Report reference and book minus bank in cents only where the difference is nonzero. Sort by reference.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H013 · Finance reconciliation

Flag duplicate bank imports. Keep the earliest bank row for each reference and signed amount, and print only the later bank row numbers in file order.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H014 · Finance reconciliation

Produce a list of references present on just one side, sorted by reference. Next to each reference put the side where it was found.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H015 · Finance reconciliation

Write every book line number alongside its running signed book balance. Bank entries must never affect the balance. Keep file order.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H016 · Finance reconciliation

I want two lists for the auditor. First list references having any negative book entry. In the second list put references whose bank total is negative. Deduplicate and alphabetize each.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H017 · Finance reconciliation

For each side find its largest absolute transaction. Break ties using the earliest row. Output side, reference and original signed cents, in side-name order.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H018 · Finance reconciliation

Give me the first bank row that takes the running bank balance below zero, including its row number and balance. Leave the report empty if this never occurs.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H019 · Finance reconciliation

Which references have equal bank and book totals but different transaction counts? Require both sides. Print just the references alphabetically.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H020 · Finance reconciliation

List every exact signed amount appearing on both sides under the same reference, once per reference and amount. Sort by reference then numeric amount.

The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H021 · Parcel dispatch

Tell me which parcels are still out for delivery. Use each parcel's last scan, keep those marked out, and list parcel IDs alphabetically.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H022 · Parcel dispatch

Print the parcel and scan ID for every transition into delivered, excluding repeated delivered scans for that parcel. Order by scan ID.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H023 · Parcel dispatch

Calculate minutes from the first pickup to the first delivery after that pickup for each parcel. Ignore parcels without both events and sort by parcel. Print parcel and minutes.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H024 · Parcel dispatch

Make one line per depot showing its name and number of distinct parcels. Rank busiest first, then alphabetically for ties.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H025 · Parcel dispatch

Give me the parcel ID and new depot each time a parcel changes depots. Ignore its first scan and consecutive scans at the same depot. Use scan order.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H026 · Parcel dispatch

List parcels that were scanned after delivery in a non-delivered state. Write each parcel only at its first such scan, in that scan order.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H027 · Parcel dispatch

Split the last scans into two manifests. In the first put delivered parcels, in the second every other parcel. Each line needs the parcel and its latest depot, sorted by parcel.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H028 · Parcel dispatch

Find idle legs of at least 30 minutes between successive scans of the same parcel. Print parcel and elapsed minutes, longest first and then by ending scan ID.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H029 · Parcel dispatch

I need the last three distinct depots visited across the fleet, most recent first. A depot visited in two of the last three scans still counts only once.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H030 · Parcel dispatch

Show every depot with zero delivered scans but at least one out scan, alongside its number of out scans. Alphabetize the depots.

The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H031 · Cold-room telemetry

Send me the sensor ID every time its temperature hits eight or above; suppress repeats until it falls to four or below. Sensors start armed. Preserve reading order.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H032 · Cold-room telemetry

For each sensor report the first minute at its peak temperature and that temperature. Sort by sensor and break tied peaks by first reading. Print sensor, minute, peak.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H033 · Cold-room telemetry

Find missing sampling intervals. Consecutive readings of the same sensor more than ten minutes apart should produce sensor, earlier minute and later minute. Order by the later reading's array position.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H034 · Cold-room telemetry

Only report warm streaks on their third consecutive reading above five. Keep separate streaks per sensor and emit its ID and that third minute, ordered by reading position.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H035 · Cold-room telemetry

Generate a daily range report for each room, grouping minute numbers into days of 1440 minutes starting at zero. Print room, day number and highest minus lowest temperature; order by room then day.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H036 · Cold-room telemetry

Which sensors moved rooms? Compare successive readings per sensor and print sensor, old room and new room only on changes, in reading order.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H037 · Cold-room telemetry

Make two lists of sensor IDs sorted alphabetically. One lists sensors ever below zero; the other lists sensors that never went above zero. A sensor may appear in both.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H038 · Cold-room telemetry

Find the lower median temperature per sensor, retaining repeated readings. For even counts take the smaller middle value. Print sensor and median alphabetically.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H039 · Cold-room telemetry

Detect conflicting readings for the same sensor at the same minute. Keep groups with at least two different temperatures. Print sensor, minute, minimum and maximum, sorted by sensor then minute.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H040 · Cold-room telemetry

Export the last reading of every sensor as a JSON array of sensor IDs, hottest last-reading first. Break equal temperatures by sensor ID.

The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H041 · Publishing desk

I need a JSON reading list of published article titles in document order. Keep the first copy of each exact title by a published article, even if the first article with that title was a draft.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H042 · Publishing desk

Show each editor's count of drafts and published articles, in that order after their name. Include editors with a zero in either column. Alphabetize by editor.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H043 · Publishing desk

Which titles have both a draft and a live article? Decode XML entities. Print each matching title once in title order.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H044 · Publishing desk

Build a JSON array of distinct section names in reverse order of their last appearance in the feed, most recent first.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H045 · Publishing desk

List the most recently mentioned live title per section. Print section and title, ordered by section. Ignore draft articles when deciding what is most recent.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H046 · Publishing desk

For each editor flag repeated titles, even across sections. Print only the second and later mentions as editor and decoded title, in document order.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H047 · Publishing desk

Make separate lists of section names. In the first put sections with both drafts and live articles, in the second sections with drafts only. Alphabetize both lists.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H048 · Publishing desk

Give me the longest decoded title in each section. Count characters, break ties by earliest article, and print section and title sorted by section.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H049 · Publishing desk

Find syndicated titles, meaning a live title attributed to at least two distinct editors. Output title and number of distinct live editors, ordered by title.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H050 · Publishing desk

I need a JSON list of the first three different editors on live articles. Scan in document order and stop after the third distinct editor; preserve that discovery order.

The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H051 · Archive inspection

Make a JSON array of the distinct final filenames of regular files in this ZIP, preserving their first appearance in archive order. Ignore directory entries.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H052 · Archive inspection

Find basename collisions in different folders of a ZIP. Write each colliding basename and its distinct parent-folder count, alphabetized by basename.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H053 · Archive inspection

Give me the three largest regular files by uncompressed size. Print full path and bytes, largest first and then path alphabetically for ties.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H054 · Archive inspection

Report unpacked bytes per top-level folder. Use a single dot for root files. Print folder and bytes, descending total then folder name.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H055 · Archive inspection

I want a JSON list of every empty regular file, sorted by full path. Empty directories must stay out of this report.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H056 · Archive inspection

Compare file payloads in the archive. For each group of byte-identical files, keep its lexicographically first path and output each other path beside the one to keep. Sort by the path being removed.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H057 · Archive inspection

Split the archive manifest into a list of root files and a list of nested files, both in ZIP entry order and using full paths. Ignore directories in both.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H058 · Archive inspection

List the distinct parent paths of files ending in .csv, matching case-insensitively. Use a dot for the root and sort the parent paths alphabetically.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H059 · Archive inspection

Which file extensions account for the most unpacked bytes? Fold extensions to lowercase, drop extensionless files, and print extension without the dot plus total bytes. Sort by descending total then extension. A filename starting with just one dot has no extension.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H060 · Archive inspection

I want the smallest nonempty file in each immediate parent folder. Print parent, full path and bytes. Break size ties by full path and sort the report by parent. Use a dot for root.

The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H061 · Project file audit

Recursively inspect my project directory for regular files with the same filename in different folders. Output the colliding filenames once each in alphabetical order.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H062 · Project file audit

Find empty regular files below the root, excluding files directly in the root. Return their relative paths in a sorted JSON array.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H063 · Project file audit

List immediate child directories that contain any regular file at any depth, along with their total file count. Ignore files at the root. Sort directory names alphabetically.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H064 · Project file audit

Which files have identical contents? Group by exact bytes, and for every group with at least two members output the smallest relative path and the number of files. Sort by that path.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H065 · Project file audit

Generate a clean source manifest. Recursively include .cpp and .hpp regular files case-insensitively but skip any path having an exact component named build. Sort the relative paths.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H066 · Project file audit

List the largest regular file under each first-level directory, including descendants. Break ties by relative path. Print directory name and relative path alphabetically by directory.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H067 · Project file audit

Make two sorted newline lists from this tree: files whose basename begins with a dot, and regular files underneath any dot-prefixed directory. Use relative paths; a file may belong in both.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H068 · Project file audit

Find case-insensitive collisions across the tree. Convert each basename to lowercase; if multiple distinct original spellings occur, print the lowercase name and spelling count, ordered by lowercase name. Filenames are ASCII.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H069 · Project file audit

Give me the relative paths of all files tied for deepest nesting in this tree, sorted alphabetically. Count parent directories, so a root file has depth zero.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H070 · Project file audit

List each immediate parent that contains both an extensionless file and a filename ending in .txt ignoring case. A lone leading dot doesn't count as an extension. Use a dot for the root and alphabetize parent paths.

The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H071 · Bookmark export

Read my URI list. After dropping comments and blank lines, reverse the URI sequence including duplicates and write a JSON array. A hash inside a URI is part of the URI.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H072 · Bookmark export

I want a shortlist of the first three distinct HTTPS bookmarks in encounter order. Ignore other schemes and match the scheme case-insensitively, but deduplicate by the exact original URI.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H073 · Bookmark export

Generate a list of hostnames for HTTP and HTTPS links only. Lowercase the hostnames and count distinct original URIs per host. Print hostname and count sorted by descending count then hostname.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H074 · Bookmark export

Collapse adjacent identical bookmark lines after skipping comments and blank lines. A later nonadjacent repeat stays. Write the remaining URIs in order, one per line.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H075 · Bookmark export

Produce separate files for local file: bookmarks and HTTPS bookmarks, ignoring all other schemes. Keep duplicates and relative order in each output; scheme matching is case-insensitive.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H076 · Bookmark export

Find bookmarks that differ only by their URL fragment. Strip from the first hash onward, group by the remaining exact text, and report bases with at least two different original URIs. Print each qualifying base once alphabetically.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H077 · Bookmark export

Which bookmarks occurred more than once? Print the exact URI and its count in order of its second occurrence, ignoring comments and blank lines.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H078 · Bookmark export

For my recent list, keep only each URI's last occurrence. Return those survivors in their original chronological order as a JSON array.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H079 · Bookmark export

List schemes in the order they first appear, normalized to lowercase. Beside each scheme print the number of bookmarks of that scheme, including repeated bookmarks.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H080 · Bookmark export

Generate a JSON array of original HTTPS bookmark strings that contain a fragment. Deduplicate exact URIs and sort by exact URI before exporting. Match the scheme without regard to case.

The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H081 · Build scheduling

I need a list of starting modules in our dependency manifest. Include every module mentioned on either side that has no prerequisites of its own, sorted alphabetically.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H082 · Build scheduling

Find the terminal products: modules appearing anywhere that are never prerequisites for another module. Output unique names alphabetically.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H083 · Build scheduling

Write a cleanup report of duplicate dependency declarations. Print the line number of each repeated prerequisite-target pair after its first appearance. Preserve manifest order.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H084 · Build scheduling

For each module with prerequisites count its DISTINCT immediate prerequisites. Print module and count, highest count first and alphabetical on ties.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H085 · Build scheduling

List the modules affected when core changes, including indirect downstream consumers. Omit core itself even if dependencies cycle. Give me a sorted JSON array.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H086 · Build scheduling

For the app module list all direct and indirect prerequisites exactly once. Exclude app, terminate on cycles, and sort the names.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H087 · Build scheduling

Find every module involved in a dependency cycle including self-dependencies. Print each module once in alphabetical order.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H088 · Build scheduling

Make two defect reports. First list direct self-dependencies once per module. Second list reciprocal dependencies between distinct modules, once per pair, smaller name first. Alphabetize both outputs.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H089 · Build scheduling

Which direct dependencies are also connected by a two-edge route through a distinct intermediate module? Print prerequisite and target once per pair in alphabetical order. Require three different modules.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H090 · Build scheduling

Give me the dependency pairs in the order they LAST occurred, retaining each exact pair once. Write the prerequisite and the dependent module on each line, oldest surviving declaration first.

The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H091 · Room bookings

Which bookings overlap in the same room? Endpoints that just touch do not overlap. Print the two booking IDs in smaller-ID-first order, and sort the list by that pair. Ignore canceled bookings.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H092 · Room bookings

List each room's earliest active booking, breaking equal start times by ID. Print room and booking ID sorted by room.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H093 · Room bookings

I need active bookings covering minute 60. The start minute is included and the end minute is excluded. Return a JSON array of their IDs sorted alphabetically.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write a JSON array of strings. For no results, write an empty array or empty text file as appropriate.

## H094 · Room bookings

Calculate occupied minutes per room after merging overlapping active bookings. Ignore canceled bookings and rooms with no active bookings. Print room and occupied minutes in room order.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H095 · Room bookings

Find the shortest active booking in each room. Print room, ID and duration; prefer alphabetical ID in ties. Sort by room.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H096 · Room bookings

Make one report of rooms with only cancellations and another of rooms with both active and canceled bookings. List room names once in each file, alphabetically.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by the first and second output file paths in the stated order. Write both files as headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H097 · Room bookings

Find active back-to-back reservations in the same room. Print the first ID and successor ID whenever one ends exactly as the other starts. Sort by the first ID then the successor.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H098 · Room bookings

Which active reservations fully contain another active reservation in the same room? Require at least one endpoint to differ. Print each containing ID once alphabetically.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H099 · Room bookings

Rank rooms by total canceled booking minutes. Sum durations even if canceled appointments overlap. Skip rooms with no cancellations; report room and total descending with ties by room.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.

## H100 · Room bookings

For each room count peak simultaneous active bookings. Departures free the room at their end minute. Ignore rooms with no active bookings and output room and peak in room order.

The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start. Make a reusable C++ command-line program taking the input path followed by one output file path. Write headerless text, one result row per line with a tab between fields. For no results, write an empty array or empty text file as appropriate.
