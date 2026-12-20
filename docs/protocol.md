Proponuję, aby każdy program był serwerem i klientem UDP.
Jako argumenty wywołania:
- port nasłuchujący serwera (wszystkie interfejsy sieciowe dla wygody) - uint16
- adres IP/nazwa hosta kolejnego serwera w pierścieniu (wystarczy w zupełności 1 kolejny) - string
- nr portu -||- - uint16
- czy inicuje jako P0 - jak dowolny niepusty string to tak, sugeruję jako konwencję `--init`
W kwestii wymiany komunikatów (2 typy):
- `T (1 byte) + htonll(uint64)`
- `A (1 byte) + htonll(uint64)`
(Network - Most Significant Byte first)