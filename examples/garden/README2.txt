JARDIN INTELLIGENT — GUIDE RAPIDE

Le jardin contient trois plantes : Succulente, Feuillage et Fruit.
Le réseau conseille l'arrosage selon le sol, la météo, l'âge et le type de plante.
Il apprend sur des données simulées : ce n'est pas un guide pour de vraies plantes.

Les commandes ci-dessous se lancent dans PowerShell, depuis le dossier du projet,
après compilation en Release / x64 (voir README.txt).

1. PREMIER LANCEMENT

  .\x64\Release\Neuronne.exe

Le programme entraîne le réseau, le sauvegarde dans jardin-modele et simule 30 jours.
Si ce dossier existe déjà, il recharge le modèle sans recommencer l'entraînement.

2. JOUER

  .\x64\Release\Neuronne.exe --garden play jardin-modele

Chaque jour, la console affiche l'état des plantes et les doses conseillées.
- Entrée : suivre les conseils de l'IA.
- 0 10 25 : choisir les doses pour Succulente, Feuillage et Fruit, dans cet ordre.
- q puis Entrée : quitter.

Chaque dose doit être 0, 10 ou 25. Ce sont des unités du simulateur, pas des ml.
Trop ou pas assez d'eau réduit la santé. À zéro, la plante meurt.
Une nouvelle partie repart de l'état initial. Jouer ne réentraîne pas le réseau.

3. CONTINUER L'ENTRAÎNEMENT

  .\x64\Release\Neuronne.exe --garden resume jardin-modele jardin-modele-v2 300

Cette commande reprend les poids appris pour au maximum 300 époques supplémentaires.
Une époque est un passage sur les exemples d'apprentissage.
Le résultat est sauvegardé dans un NOUVEAU dossier ; le modèle d'origine reste intact.
Si jardin-modele-v2 existe déjà, choisir un autre nom, par exemple jardin-modele-v3.

Le programme garde les meilleurs poids selon la validation et peut s'arrêter plus tôt.
Si la reprise n'améliore rien, il conserve les poids de départ.
La reprise utilise les mêmes exemples ; elle n'ajoute pas de nouvelles données.

Pour utiliser la version obtenue, préciser son dossier :
  .\x64\Release\Neuronne.exe --garden play jardin-modele-v2

Sans arguments, le programme continue d'utiliser jardin-modele.

4. REPARTIR DE ZÉRO

  .\x64\Release\Neuronne.exe --garden train jardin-modele-neuf 350

train crée un nouveau réseau ; resume poursuit un réseau existant.
Le dossier de destination doit être nouveau dans les deux cas.
Le nombre d'époques est facultatif : 350 par défaut, entre 1 et 5000.

5. VOIR LES RÉSULTATS

  .\x64\Release\Neuronne.exe --garden evaluate jardin-modele-v2
  .\x64\Release\Neuronne.exe --garden simulate jardin-modele-v2 30 5050

evaluate mesure les erreurs sur 450 situations séparées de l'apprentissage.
simulate compare la santé et l'eau consommée par l'IA, une règle simple et aucun arrosage.
Ici, 30 est le nombre de jours (1 à 90) et 5050 fixe la météo pour reproduire l'essai.
Le réseau n'est pas garanti meilleur que la règle simple.

SAUVEGARDES ET AIDE

Garder ensemble les fichiers du dossier modèle :
- network.nn : ce que le réseau a appris.
- garden.txt : le format du modèle jardin.
- history.csv : l'évolution des erreurs pendant l'entraînement.

Les sauvegardes contiennent le modèle, pas l'état d'une partie.
Pour toutes les commandes : .\x64\Release\Neuronne.exe --garden help
