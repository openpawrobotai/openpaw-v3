import 'package:firebase_auth/firebase_auth.dart';
import 'package:firebase_database/firebase_database.dart';

/// One AI camera insight, stored under users/{uid}/insights/{id}.
class Insight {
  final String id;
  final String text;
  final String petName;
  final int ts; // epoch ms

  const Insight(
      {required this.id, required this.text, required this.petName, required this.ts});

  factory Insight.fromMap(String id, Map<dynamic, dynamic> m) => Insight(
        id: id,
        text: (m['text'] ?? '').toString(),
        petName: (m['petName'] ?? '').toString(),
        ts: m['ts'] is int ? m['ts'] as int : 0,
      );

  DateTime get time => DateTime.fromMillisecondsSinceEpoch(ts);
}

class InsightService {
  DatabaseReference? get _ref {
    final uid = FirebaseAuth.instance.currentUser?.uid;
    if (uid == null) return null;
    return FirebaseDatabase.instance.ref('users/$uid/insights');
  }

  Future<void> add(String text, String petName) async {
    final ref = _ref;
    if (ref == null) return;
    await ref.push().set({
      'text': text,
      'petName': petName,
      'ts': ServerValue.timestamp,
    });
  }

  /// Most-recent-first stream of saved insights.
  Stream<List<Insight>> watch() {
    final ref = _ref;
    if (ref == null) return Stream.value(const []);
    return ref.onValue.map((event) {
      final list = <Insight>[];
      for (final c in event.snapshot.children) {
        if (c.value is Map) list.add(Insight.fromMap(c.key!, c.value as Map));
      }
      list.sort((a, b) => b.ts.compareTo(a.ts));
      return list;
    });
  }
}
