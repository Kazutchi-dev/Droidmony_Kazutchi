package droidmony
import kotlin.random.Random
private fun oldTicks(stat: String): Long { val f = stat.substringAfterLast(") ", "").split(' '); return if (f.size < 13) 0 else (f[11].toLongOrNull() ?: 0) + (f[12].toLongOrNull() ?: 0) }
private fun oldOwn(status: String): Long { var n = 0L; for (l in status.lineSequence()) if (l.startsWith("RssAnon:") || l.startsWith("VmSwap:")) n += l.filter { it.isDigit() }.toLongOrNull() ?: 0; return n * 1024 }
class PvrCountersTest {
    @kotlin.test.Test fun counters(){
    val r=Random(123);val vals=listOf("0","-1","+9","-9223372036854775808","9223372036854775807","9223372036854775808","-9223372036854775809","", "x")
    repeat(100000){
        val fields=List(r.nextInt(4,54)){if(r.nextInt(10)==0)vals.random(r) else r.nextLong(0,10000000).toString()}
        val stat="12 (name) x) (some thing) "+fields.joinToString(" ")
        check(oldTicks(stat)==ProcCounters.ticks(stat)){stat}
        val status="Name: test\nRssAnon:\t${vals.random(r)} kB\nVmRSS: ${r.nextInt()} kB\nVmSwap: ${r.nextLong(0,50000)} kB\n";check(oldOwn(status)==ProcCounters.own(status)){status}
    }
    for(s in listOf("", "foo", "1 (a) ", "1 (a) S 1 2 3 4 5 6 7 8 9 10 22 34 0"))check(oldTicks(s)==ProcCounters.ticks(s))

        check(Meter.chip(emptyList()) == 0f)
        check(Meter.chip(listOf(1 to 5000L, 1 to 130L, 2 to 131000L)) == 67.5f)
        check(Meter.sensor("GPU-2") == 2 && Meter.sensor("cpu1") == 1)
    }
}
