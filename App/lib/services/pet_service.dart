import 'package:firebase_auth/firebase_auth.dart';
import 'package:firebase_database/firebase_database.dart';

import '../models/pet.dart';

/// Pet CRUD on the shared pawme Firebase RTDB, scoped to the signed-in user
/// (users/{uid}/pets). Same DB the AuthService writes the user record to.
class PetService {
  DatabaseReference? get _ref {
    final uid = FirebaseAuth.instance.currentUser?.uid;
    if (uid == null) return null;
    return FirebaseDatabase.instance.ref('users/$uid/pets');
  }

  /// Live list of the user's pets.
  Stream<List<Pet>> watchPets() {
    final ref = _ref;
    if (ref == null) return Stream.value(const []);
    return ref.onValue.map((event) {
      final pets = <Pet>[];
      for (final c in event.snapshot.children) {
        if (c.value is Map) {
          pets.add(Pet.fromMap(c.key!, c.value as Map));
        }
      }
      pets.sort((a, b) => a.name.toLowerCase().compareTo(b.name.toLowerCase()));
      return pets;
    });
  }

  Future<void> addPet(Pet pet) async {
    final ref = _ref;
    if (ref == null) return;
    await ref.push().set(pet.toMap());
  }

  Future<void> updatePet(Pet pet) async {
    final ref = _ref;
    if (ref == null) return;
    await ref.child(pet.id).update(pet.toMap());
  }

  Future<void> deletePet(String id) async {
    final ref = _ref;
    if (ref == null) return;
    await ref.child(id).remove();
  }
}
