NEURONNE — RÉSEAU DE NEURONES

Ce projet contient un réseau de neurones (MLP) et un jardin simulé.
Le réseau apprend à prévoir l'effet de l'arrosage pour conseiller une dose d'eau.
Tout fonctionne en console.

DÉMARRER

1. Ouvrir Neuronne.slnx dans Visual Studio avec les outils de développement C++.
2. Choisir Release / x64.
3. Lancer avec Ctrl+F5, sans arguments.

Au premier lancement, le programme entraîne le réseau et sauvegarde le modèle
dans jardin-modele, puis simule 30 jours. Ensuite, il réutilise cette sauvegarde.
Les modèles sont créés dans le dossier depuis lequel le programme est lancé.

Pour jouer, ouvrir PowerShell dans le dossier du projet après compilation :
  .\x64\Release\Neuronne.exe --garden play jardin-modele

Voir README2.txt pour les commandes du jardin et la reprise d'entraînement.
Si Debug affiche une erreur MSPDB140.DLL sur ce poste, utiliser Release / x64.

AUTRES DÉMONSTRATIONS

  .\x64\Release\Neuronne.exe --demo xor
  .\x64\Release\Neuronne.exe --demo regression
  .\x64\Release\Neuronne.exe --demo classification

Ces exemples apprennent une règle logique, une fonction ou des catégories de points.
Ils sauvegardent leur modèle dans un fichier .nn, remplacé à chaque entraînement.
Pour afficher l'aide : .\x64\Release\Neuronne.exe --help

OÙ TROUVER LE CODE ?

- NeuralNetwork.h / .cpp : réseau, apprentissage et sauvegarde.
- Garden.h / .cpp : plantes, simulation et choix de l'arrosage.
- GardenApp.cpp : commandes du jardin et entraînement.
- Neuronne.cpp : point d'entrée minimal.
- Application.h / .cpp : commandes, démonstrations et gestion des erreurs.

LANCER LES TESTS

Dans une invite développeur Visual Studio, depuis le dossier du projet :
  msbuild tests\NeuronneTests.vcxproj /p:Configuration=Release /p:Platform=x64
  tests\x64\Release\NeuronneTests.exe
  msbuild tests\GardenTests.vcxproj /p:Configuration=Release /p:Platform=x64
  tests\x64\Release\GardenTests.exe

Les tests du jardin entraînent leur propre modèle et créent des fichiers temporaires.

