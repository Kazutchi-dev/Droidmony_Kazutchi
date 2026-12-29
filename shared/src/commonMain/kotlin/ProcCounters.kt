package droidmony

/** Parse kernel counters directly without per-field substrings or lists. */
internal object ProcCounters {
    private fun signedDecimal(s: String, begin: Int, end: Int): Long {
        if (begin >= end) return 0L
        var p = begin
        val minus = s[p] == '-'
        if (minus || s[p] == '+') p++
        if (p == end) return 0L
        val limit = if (minus) Long.MIN_VALUE else -Long.MAX_VALUE
        var n = 0L
        while (p < end) {
            val d = s[p++] - '0'
            if (d !in 0..9 || n < limit / 10) return 0L
            n *= 10
            if (n < limit + d) return 0L
            n -= d
        }
        return if (minus) n else -n
    }
    fun ticks(stat: String): Long {
        val marker = stat.lastIndexOf(") ")
        if (marker < 0) return 0L
        var at = marker + 2
        var total = 0L
        for (field in 0..12) {
            val space = stat.indexOf(' ', at)
            val end = if (space < 0) stat.length else space
            if (field >= 11) total += signedDecimal(stat, at, end)
            if (space < 0) return if (field == 12) total else 0L
            at = space + 1
        }
        return total
    }
    fun own(status: String): Long {
        var at = 0
        var total = 0L
        while (at < status.length) {
            val next = status.indexOf('\n', at)
            val end = if (next < 0) status.length else next
            val key = when {
                status.startsWith("RssAnon:", at) -> 8
                status.startsWith("VmSwap:", at) -> 7
                else -> 0
            }
            if (key != 0) {
                var value = 0L
                var overflow = false
                for (i in at + key until end) {
                    val digit = status[i] - '0'
                    if (digit !in 0..9) continue
                    if (value > (Long.MAX_VALUE - digit) / 10) { overflow = true; break }
                    value = value * 10 + digit
                }
                if (!overflow) total += value
            }
            at = end + 1
        }
        return total * 1024
    }
}
