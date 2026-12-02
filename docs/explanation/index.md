# Explanation

Background reading: why tdslite works the way it does. None of this is needed
to use the library, but it helps you make good choices with it.

- [Design goals](design.md): what tdslite is for, and what it leaves out
- [The network abstraction](network-abstraction.md): why the library
  doesn't do its own networking
- [Memory model](memory-model.md): where the bytes go, and why rows arrive
  through a callback
- [TDS versions and encryption](tds-and-tls.md): what TDS 7.1 and TDS 8.0
  strict mode mean for you
