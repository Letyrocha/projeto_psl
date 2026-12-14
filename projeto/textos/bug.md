## Bugs

### Arrumado — `/quem` não autocompleta

O autocompletar não funciona para `/quem` (e talvez para extras/aliases?).

```text
user0> /quem
usuarios: user2
user0> /q
```

O autocompletar insere um espaço no fim, e o comando deixa de ser reconhecido:

```text
user2 [user0]> /ajuda 
comando desconhecido: /ajuda  (tente /ajuda)
user2 [user0]> /ajuda
comandos disponiveis:
```

### Arrumado — `/conversar` não encontra o usuário

O autocompletar insere um espaço no fim do nome do usuário, e o comando não o encontra:

```text
user2> /conversar user0 
erro 5: usuario nao encontrado
user2> /conversar user0
conversa aberta com user0
```

### Aberto — o autocompletar de `/conversar` repete o mesmo usuário

```text
user2 [1]> /conversar 1
erro 7: ja em conversa
user2 [1]> /conversar 1 1 1
```

Como não é possível conversar com mais de um usuário ao mesmo tempo, não faz sentido o autocompletar continuar sugerindo usuários:

```text
1> /usuarios
usuarios: tres ola
1> /conversar
ola   tres
1> /conversar
ola   tres
1> /conversar ola
ola   tres
1> /conversar ola tres
erro 5: usuario nao encontrado
```

### Aberto — o autocompletar não mostra os usuários que entraram antes

O autocompletar atualiza a lista de usuários, mas quem já estava conectado não vê os novos usuários.

1. `1` e `aa` veem os dois usuários:

```text
aa [vv]> /encerrar
conversa encerrada
* re entrou
aa> /conversar
re  vv
```

2. `vv` vê apenas os usuários que entraram depois:

```text
* re entrou
vv> /conversar re
```

3. `re` não vê ninguém:

```text
re> /conversar
```
