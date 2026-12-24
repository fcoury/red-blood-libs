//! A small file with most of what red's queries look for.
use std::{collections::HashMap, fmt};

/// Counts words. Größe: é世👩
#[derive(Debug, Clone)]
pub struct Counter<'a, T: fmt::Display> {
    words: HashMap<&'a str, usize>,
    pub limit: Option<T>,
}

const MAX_WORDS: usize = 1_000;
static NAME: &str = r#"raw "text""#;

impl<'a, T: fmt::Display> Counter<'a, T> {
    pub fn add(&mut self, text: &'a str) -> Result<(), Error> {
        for word in text.split(' ').filter(|w| !w.is_empty()) {
            *self.words.entry(word).or_insert(0) += 1; // one more
        }
        match self.words.len() {
            0 => Err(Error::Empty),
            n if n > MAX_WORDS => {
                println!("too many: {n} {:?}", 'x');
                Err(Error::Full(n))
            }
            _ => Ok(()),
        }
    }
}

/* A block
   comment */
enum Error { Empty, Full(usize) }

#[test]
fn counts() {
    let mut c: Counter<u8> = Counter { words: HashMap::new(), limit: None };
    c.add("a b a").unwrap();
    assert_eq!(c.words["a"], 2);
    let broken = if c.words.len() == { 3 ;
}
