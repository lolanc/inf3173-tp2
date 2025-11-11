# TP2 - Crieur (Automne 2025)

Le TP2 consiste à implémenter un service "crieur" qui prend une chaîne de caractères en entrée et retourne la même chaîne de caractères en majuscule suivie de trois points d'exclamation (ex.: en entrée "abcdef." et en sortie "ABCDEF!!!"). Ce service est accessible à travers un socket UNIX.


## Description de l'outil

```
./crieur CHEMIN_SOCKET_UNIX
```

L'appel à l'outil doit créer un socket UNIX au chemin indiqué par le paramètre "CHEMIN_SOCKET_UNIX" et démarrer un service qui répond aux spécifications des sections suivantes.

## Communication entre les processus

En plus de la connexion faite par le client via un socket UNIX, vous devez implémenter votre service en utilisant 3 processus enfant dont les tâches sont spécifiées ci-dessous. Globalement, les communications entre les différents composants devraient correspondre à ceci.

![Diagramme](diagramme.png)

Les enfants de "maître" doivent être créés avec un appel à `fork` par le processus "maître".

Les communications entre le client et le serveur ("maître") doivent se faire par le socket UNIX uniquement.

Les communications entre le "maître" et les processus enfant (A, B et C) doivent se faire uniquement avec des tubes.

## Tâches des processus

### Tâches du maître

Le "maître" a les responsabilités suivantes:
 - Recevoir et gérer les connexions au socket UNIX.
 - Lire les données des sockets UNIX et de les envoyer au processus A. 
 - Recevoir les données du processus C et les retourner au client qui a fait la demande.
 - Tant qu'il n'a pas reçu de données qui contiennent un "." et la réponse associée par le processus C, il doit traiter en continue les données qu'il reçoit.
 - Lorsqu'un message a été complètement répondu à un client, le maître doit fermer la connexion socket avec le client.
 - Le processus maître doit terminer ces processus enfant lorsqu'un signal SIGTERM ou SIGINT lui est envoyé.

### Tâches du processus A (Majuscule)

Le processus A a les responsabilités suivantes:
 - Recevoir les données du "maître".
 - Remplacer les caractères minuscules par des caractères majuscules. Vous pouvez assumer l'utilisation de ASCII simplifié (pas de caractères accentués).
 - Envoyer les données transformées au processus B.

### Tâche du processus B (Pause)

Le processus B a les responsabilités suivantes:
 - Recevoir les données du processus A.
 - Attendre 1 seconde avant de passer à la prochaine étape. L'attente doit survenir une seule fois par message envoyé par le client. Si le client envoie un long message, la pause de 1 seconde doit survenir une seule fois au premier segment du message.
 - Envoyer le contenu reçu au processus C.

### Tâche du processus C (Intonation)

Le processus C a les responsabilités suivantes:
 - Recevoir les données du processus B.
 - Si un "." est présent dans la chaîne de caractères, le point doit être retiré et trois "!" doivent être ajoutés à la chaîne. On considère que la chaîne en entrée se termine au premier "." (toutes les données après sont ignorées).
 - Envoyer les données transformées au "maître".

## Gestion des erreurs

Les comportements suivants sont attendus
 - Si la création du socket UNIX ou des processus enfant échoue, le programme principal doit se terminer avec le code 1.
 - Si une erreur de lecture survient lors de la lecture d'un socket, vous devez fermer le socket et continuer normalement l'exécution. 

## Contraintes d'implémentation

Les contraintes suivantes doivent être respectées pour ce TP.

 - Aucun "thread" ne peut être créé. La gestion du parallèlisme doit se faire avec poll, select ou epoll.
 - Vous ne pouvez pas utiliser de tampon de taille supérieur à 5000 octets. Votre service doit faire une gestion en continu des données pour les messages plus longs.
 - Vous ne pouvez pas utiliser de librairie haut niveau pour la gestion du parallélisme, l'envoi de message et la structure de messages (ex.: protobuf). Vous devez utiliser les appels bas niveau pour interagir avec les sockets et les tubes.
 - Les processus ne devraient pas garder de descripteur de fichier inutilisé ouvert. Après un fork, vous devriez fermer les embouts inutilisés de vos tubes.
 - Pour faciliter la démarcation de chaque partie du projet, le code du processus "maître" et de chaque processus enfant doit être au minimum dans des fonctions différentes.

## Évaluation

Les évaluations seront validées avec les commandes suivantes dans l'environnement labunix.

```
make
make test
```

### Partie 1 (40%)

Cette partie est évaluée dans les tests publics.

Vous devez supporter les éléments suivants:
 - Le traitement de courts messages <1000 octets avec un seul client connecté à la fois.
 - Les éléments mentionnés dans la section "Gestion des erreurs".

### Partie 2 (60%)

Cette partie est évaluée dans des tests privés. On vous recommande fortement de coder vos propres tests privés pour vous assurer de bien respecter les requis.

Vous devez supporter les éléments suivants:
 - Le traitement de message pouvant aller jusqu'à 4Mo.
 - Il peut y avoir jusqu'à 10 clients connectés simultanément.
 - Il doit y avoir entre 1 seconde minimum et 2 secondes maximum de délai entre l'envoi du message et la réception de la réponse. Ce délai s'applique aussi lorsqu'il y a des connexions simultanées. Si 10 clients envoient un message en même temps, les 10 clients doivent recevoir leur réponse en même temps après 1 seconde.

### Pénalités

Vous pouvez perdre jusqu'à 20% de votre note pour chacun des éléments suivants s'ils ont des défauts

 - La lisibilité de votre code (ex.: commentaires, nomenclature des variables, etc.)
 - La simplicité et la conception de votre code (ex.: code inutilement complexe, code fragile, etc.)
 - La gestion des erreurs
 - La gestion de la mémoire
 - La gestion des ressources
 - L'utilisation des bonnes pratiques de développement C (ex.: ne pas avoir de comportement indéterminé)
 - Le respect des consignes de l'énoncé.

## Piste de départ

On vous recommande de commencer avec une implémentation naïve capable de répondre aux exigences de la "Partie 1". Les éléments de la "Partie 2" demandent plus de réflexion pour être bien gérés.

Vous pouvez structurer les données échangées entre les processus comme vous le désirez (sauf pour l'échange entre le client et le serveur). Pour mener à bien l'implémentation, vous allez rapidement vous rendre compte que des métadonnées sont très utiles. Vous n'êtes pas contraint à uniquement envoyer le message original ou transformé dans les tubes. Vous pouvez ajouter des informations qui circulent dans les tubes.

Si cela facilite le développement de votre code, vous pouvez optionnellement coder chaque partie du projet (maître et enfants) dans des fichiers C différents. Si vous prenez cette avenue, le "main" doit rester dans le fichier "crieur.c".

## Mentions supplémentaires importantes

⚠️ Intégrité académique - Si vous travailler sur un dépôt git, le rendre public ou rendre public votre code ici ou ailleurs ; ou faire des MR contenant votre code vers ce dépôt principal (ou vers tout autre dépôt public) sera considéré comme du plagiat.

⚠️ Si votre programme ne compile pas ou ne passe aucun test public, une note de 0 sera automatiquement attribuée, et cela indépendamment de la qualité de code source ou de la quantité de travail mise estimée. Il est ultimement de votre responsabilité de tester et valider votre programme.
