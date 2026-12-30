#pragma once

// One-way publication: wait on the actual word, not a periodic timer.
// Futex must compare the word with the expected value before sleeping.
namespace msh_native {
template<class Futex,class T> T waitNonzero(T& word){
    T value;
    while(!(value=__atomic_load_n(&word,__ATOMIC_ACQUIRE)))
        Futex::wait(&word,T{});
    return value;
}
template<class Futex,class T> void publish(T& word,T value){
    __atomic_store_n(&word,value,__ATOMIC_RELEASE);
    if(value)Futex::wakeAll(&word);
}
}
